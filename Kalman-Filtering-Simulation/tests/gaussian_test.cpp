#include "gaussian.hpp"

#include <gtest/gtest.h>

#include <Eigen/LU>
#include <cmath>
#include <limits>

#include "kfs/angle.hpp"
#include "kfs/random.hpp"
#include "motion_model.hpp"
#include "unscented.hpp"

using namespace kfs;

namespace {

template <int N>
Matrix<N> random_covariance(Random& random, double scale = 1.0) {
    Matrix<N> a;
    for (int i = 0; i < N * N; ++i) a(i / N, i % N) = scale * random.normal();
    return a * a.transpose() + 0.05 * scale * scale * Matrix<N>::Identity();
}

template <int Rows, int Columns>
Matrix<Rows, Columns> random_matrix(Random& random) {
    Matrix<Rows, Columns> m;
    for (int r = 0; r < Rows; ++r) {
        for (int c = 0; c < Columns; ++c) m(r, c) = random.normal();
    }
    return m;
}

TEST(KalmanUpdate, WorkedByHand) {
    // One quantity, estimated as 10 with variance 4, measured as 13 with variance 12.
    Gaussian<1> state;
    state.mean << 10;
    state.covariance << 4;
    Linearised<1, 1> z;
    z.innovation << 3;
    z.jacobian << 1;
    z.noise << 12;
    const KalmanUpdate<1, 1> update(state, z);
    EXPECT_DOUBLE_EQ(update.nis(), 9.0 / 16.0);
    EXPECT_DOUBLE_EQ(update.log_determinant(), std::log(16.0));
    update.apply(state);
    EXPECT_DOUBLE_EQ(state.mean[0], 10.75);      // gain 1/4
    EXPECT_DOUBLE_EQ(state.covariance(0, 0), 3);  // 1 / (1/4 + 1/12)
}

TEST(KalmanUpdate, JosephFormEqualsTheTextbookFormula) {
    Random random(1, Stream::gyro);
    for (int round = 0; round < 200; ++round) {
        Gaussian<5> state;
        state.mean = random_matrix<5, 1>(random);
        state.covariance = random_covariance<5>(random);
        const Linearised<5, 2> z{random_matrix<2, 1>(random), random_matrix<2, 5>(random), random_covariance<2>(random)};
        const Matrix<2> s = z.jacobian * state.covariance * z.jacobian.transpose() + z.noise;
        const Matrix<5, 2> gain = state.covariance * z.jacobian.transpose() * s.inverse();
        const Vector<5> mean = state.mean + gain * z.innovation;
        const Matrix<5> covariance = (Matrix<5>::Identity() - gain * z.jacobian) * state.covariance;
        const KalmanUpdate<5, 2> update(state, z);
        EXPECT_NEAR(update.nis(), z.innovation.dot(s.inverse() * z.innovation), 1e-9 * (1 + update.nis()));
        EXPECT_NEAR(update.log_determinant(), std::log(s.determinant()), 1e-9);
        update.apply(state);
        EXPECT_LT((state.mean - mean).norm(), 1e-9);
        EXPECT_LT((state.covariance - covariance).norm(), 1e-9);
        EXPECT_EQ(state.covariance, state.covariance.transpose().eval());
    }
}

TEST(KalmanUpdate, StaysPositiveDefiniteWithExtremeCertainty) {
    // A nearly perfect sensor after a hopeless start, again and again.
    Gaussian<4> state;
    state.covariance = 1e6 * Matrix<4>::Identity();
    Linearised<4, 2> z;
    z.jacobian = Matrix<2, 4>::Identity();
    z.jacobian(0, 2) = 1.0;
    z.noise = 1e-6 * Matrix<2>::Identity();
    for (int i = 0; i < 1000; ++i) {
        z.jacobian(1, 3) = 1e-3 * i;
        z.innovation.setZero();
        KalmanUpdate<4, 2>(state, z).apply(state);
        ASSERT_NO_THROW(cholesky<4>(state.covariance, "test")) << i;
    }
}

TEST(Cholesky, RefusesWhatIsNotPositiveDefinite) {
    Matrix<2> bad;
    bad << 1, 2, 2, 1;
    EXPECT_THROW(cholesky<2>(bad, "bad"), FilterError);
    bad << 1, 0, 0, std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(cholesky<2>(bad, "bad"), FilterError);
    bad << std::numeric_limits<double>::infinity(), 0, 0, 1;
    EXPECT_THROW(cholesky<2>(bad, "bad"), FilterError);
}

TEST(Unscented, WeightsAreNeverNegative) {
    double mean = 0.0;
    for (int i = 0; i < SigmaPoints<5>::count; ++i) {
        EXPECT_GE(SigmaPoints<5>::mean_weight(i), 0.0);
        EXPECT_GE(SigmaPoints<5>::covariance_weight(i), 0.0);
        mean += SigmaPoints<5>::mean_weight(i);
    }
    EXPECT_NEAR(mean, 1.0, 1e-15);
}

TEST(Unscented, EqualsTheLinearFilterOnALinearProblem) {
    Random random(2, Stream::gyro);
    for (int round = 0; round < 200; ++round) {
        Gaussian<5> state;
        state.mean = 10.0 * random_matrix<5, 1>(random);
        state.covariance = random_covariance<5>(random);
        const Matrix<5> f = random_matrix<5, 5>(random);
        const auto moved = unscented_transform<5, 5>(state, [&](const Vector<5>& x) { return Vector<5>(f * x); }, -1);
        EXPECT_LT((moved.result.mean - f * state.mean).norm(), 1e-9);
        EXPECT_LT((moved.result.covariance - f * state.covariance * f.transpose()).norm(), 1e-9);

        const Matrix<2, 5> h = random_matrix<2, 5>(random);
        const Vector<2> measured = random_matrix<2, 1>(random);
        const Matrix<2> noise = random_covariance<2>(random);
        Gaussian<5> linear = state;
        const KalmanUpdate<5, 2> exact(state, {measured - h * state.mean, h, noise});
        exact.apply(linear);
        const KalmanUpdate<5, 2> approximate(
            state, unscented_linearisation<5, 2>(state, [&](const Vector<5>& x) { return Vector<2>(h * x); }, -1,
                                                 measured, noise));
        EXPECT_NEAR(approximate.nis(), exact.nis(), 1e-9 * (1 + exact.nis()));
        Gaussian<5> unscented = state;
        approximate.apply(unscented);
        EXPECT_LT((unscented.mean - linear.mean).norm(), 1e-9);
        EXPECT_LT((unscented.covariance - linear.covariance).norm(), 1e-9);
    }
}

TEST(Unscented, AveragesDirectionsAcrossTheWrap) {
    // Directions around 180 degrees: the plain mean of +179 and -179 would be 0.
    Gaussian<1> state;
    state.mean << pi;
    state.covariance << 0.04;
    const auto out = unscented_transform<1, 1>(state, [](const Vector<1>& x) { return Vector<1>(wrap_angle(x[0])); }, 0);
    EXPECT_NEAR(std::abs(out.result.mean[0]), pi, 1e-9);
    EXPECT_NEAR(out.result.covariance(0, 0), 0.04, 1e-9);
    EXPECT_NEAR(out.cross(0, 0), 0.04, 1e-9);
}

TEST(Unscented, FollowsACurvedFunctionBetterThanItsTangent) {
    // The distance to a point 10 m ahead with 3 m uncertainty to the side is 10.45 m on average, not 10 m.
    State mean = State::Zero();
    Gaussian<state_size> state;
    state.mean = mean;
    state.covariance = Vector<5>(1e-6, 9, 1e-6, 1e-6, 1e-6).asDiagonal();
    const auto view = unscented_transform<state_size, 2>(
        state, [](const State& s) { return view_of(s, Eigen::Vector2d(10, 0)); }, 1);
    Random random(4, Stream::gyro);
    double sum = 0.0;
    const int count = 200'000;
    for (int i = 0; i < count; ++i) sum += std::hypot(10.0, 3.0 * random.normal());
    EXPECT_NEAR(view.result.mean[0], sum / count, 0.05);
}

// --- Motion and measurement models -------------------------------------------------------------------------------------

/// Derivative by central differences with one step of extrapolation (error of order h^4).
template <int Rows, class Function>
Matrix<Rows, state_size> numerical_jacobian(Function&& function, const State& at, int angle) {
    Matrix<Rows, state_size> jacobian;
    const auto slope = [&](int i, double h) {
        Vector<Rows> difference = function(at + h * State::Unit(i)) - function(at - h * State::Unit(i));
        difference[angle] = wrap_angle(difference[angle]);
        return Vector<Rows>(difference / (2 * h));
    };
    for (int i = 0; i < state_size; ++i) jacobian.col(i) = (4.0 * slope(i, 5e-4) - slope(i, 1e-3)) / 3.0;
    return jacobian;
}

State random_state(Random& random) {
    State s;
    s << random.between(-100, 100), random.between(-100, 100), random.between(-pi, pi), random.between(-10, 10),
        random.between(-0.1, 0.1);
    return s;
}

TEST(MotionModel, JacobianMatchesNumericalDifferentiation) {
    Random random(5, Stream::gyro);
    for (int round = 0; round < 1000; ++round) {
        const State state = random_state(random);
        const double seconds = random.between(0.001, 2.0);
        // Every third time the vehicle goes straight on, where the formula divides by almost nothing.
        const TurnInput turn{round % 3 == 0 ? state[ioffset] + 1e-9 * random.normal() : random.between(-1, 1), round % 7 != 0};
        const StateMatrix exact = propagation_jacobian(state, turn, seconds);
        const StateMatrix numerical = numerical_jacobian<state_size>(
            [&](const State& s) { return propagated(s, turn, seconds); }, state, iheading);
        ASSERT_LT((exact - numerical).norm() / exact.norm(), 1e-6) << round;
    }
}

TEST(MeasurementModel, JacobianMatchesNumericalDifferentiation) {
    Random random(6, Stream::gyro);
    for (int round = 0; round < 1000; ++round) {
        const State state = random_state(random);
        const double range = random.between(1.0, 80.0);
        const double direction = random.between(-pi, pi);
        const Eigen::Vector2d beacon =
            state.head<2>() + range * Eigen::Vector2d(std::cos(direction), std::sin(direction));
        const Matrix<2, state_size> exact = view_jacobian(state, beacon);
        const Matrix<2, state_size> numerical =
            numerical_jacobian<2>([&](const State& s) { return view_of(s, beacon); }, state, 1);
        ASSERT_LT((exact - numerical).norm() / exact.norm(), 1e-6) << round;
        const Vector<2> view = view_of(state, beacon);
        ASSERT_NEAR(view[0], range, 1e-9);
        ASSERT_NEAR(wrap_angle(view[1] + state[iheading] - direction), 0.0, 1e-9);
    }
}

TEST(MotionModel, IsTheArcOfTheVehicle) {
    // A speed of 4 m/s and a turn rate of 0.5 rad/s make a circle with a radius of 8 m.
    State state;
    state << 1, 2, 0, 4, 0.1;
    const State half_circle = propagated(state, {0.6, true}, pi / 0.5);
    EXPECT_NEAR(half_circle[ix], 1, 1e-12);
    EXPECT_NEAR(half_circle[iy], 2 + 16, 1e-12);
    EXPECT_NEAR(std::abs(half_circle[iheading]), pi, 1e-12);
}

TEST(ProcessNoise, DoesNotDependOnHowTimeIsDivided) {
    // Two short predictions have to give the same uncertainty as a long one, or the tuning depends on the step.
    const NoiseDensity density{1.0, 0.01, 1e-4};
    State state;
    state << 0, 0, 0.7, 6, 0.0;
    const TurnInput straight{0.0, true};
    const double t = 0.5;
    const State middle = propagated(state, straight, t);
    const StateMatrix f = propagation_jacobian(middle, straight, t);
    const StateMatrix twice =
        f * process_noise(state, straight, density, t) * f.transpose() + process_noise(middle, straight, density, t);
    const StateMatrix once = process_noise(state, straight, density, 2 * t);
    EXPECT_LT((twice - once).norm() / once.norm(), 1e-12);
}

TEST(ProcessNoise, MatchesSimulatedDisturbances) {
    const NoiseDensity density{0.5, 0.002, 1e-4};
    State state;
    state << 0, 0, 1.0, 5, 0.0;
    const TurnInput turn{0.3, true};
    const double seconds = 1.0;
    Random random(8, Stream::gyro);
    const State end = propagated(state, turn, seconds);
    StateMatrix sum = StateMatrix::Zero();
    const int runs = 20'000;
    const int parts = 50;
    const double h = seconds / parts;
    for (int run = 0; run < runs; ++run) {
        State s = state;
        for (int i = 0; i < parts; ++i) {
            s = propagated(s, turn, h);
            s[ispeed] += std::sqrt(density.speed * h) * random.normal();
            s[iheading] += std::sqrt(density.turn * h) * random.normal();
            s[ioffset] += std::sqrt(density.offset * h) * random.normal();
        }
        State error = s - end;
        error[iheading] = wrap_angle(error[iheading]);
        sum += error * error.transpose();
    }
    const StateMatrix simulated = sum / runs;
    const StateMatrix formula = process_noise(state, turn, density, seconds);
    for (int i = 0; i < state_size; ++i) {
        for (int j = 0; j < state_size; ++j) {
            const double scale = std::sqrt(formula(i, i) * formula(j, j));
            EXPECT_NEAR(simulated(i, j) / scale, formula(i, j) / scale, 0.06) << i << ' ' << j;
        }
    }
}

}  // namespace
