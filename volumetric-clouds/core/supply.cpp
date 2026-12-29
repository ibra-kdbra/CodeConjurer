#include "supply.hpp"

#include <utility>

namespace nimbus {

Supply::Supply(int threads, std::function<void()> news) : threads_(threads), news_(std::move(news)), thread_([this] { run(); }) {}

Supply::~Supply() {
    {
        const std::lock_guard lock(mutex_);
        ends_ = true;
        cancel_ = true;
    }
    changed_.notify_all();
    thread_.join();
}

void Supply::request(const Settings& settings) {
    const Wish wish{Workshop::shapeRecipe(settings), Workshop::detailRecipe(settings), static_cast<std::uint32_t>(settings.whole(Id::Seed)), settings.terrainFile};
    {
        const std::lock_guard lock(mutex_);
        const std::optional<Wish>& newest = wanted_ ? wanted_ : working_;
        if (newest == wish) return;
        wanted_ = wish;
        cancel_ = true;
    }
    changed_.notify_all();
}

Parts Supply::parts() const {
    const std::lock_guard lock(mutex_);
    return parts_;
}

bool Supply::isReady() const {
    const std::lock_guard lock(mutex_);
    return !wanted_ && !working_;
}

std::optional<std::string> Supply::takeProblem() {
    const std::lock_guard lock(mutex_);
    return std::exchange(problem_, std::nullopt);
}

void Supply::run() {
    while (true) {
        Wish wish;
        {
            std::unique_lock lock(mutex_);
            changed_.wait(lock, [&] { return ends_ || wanted_; });
            if (ends_) return;
            wish = *wanted_;
            working_ = std::exchange(wanted_, std::nullopt);
            cancel_ = false;
        }
        std::string problem;
        try {
            makeField(wish);
            // Something to look at after a moment.
            Wish small = wish;
            small.shape.size = std::min(small.shape.size, smallSize);
            small.detail.size = std::min(small.detail.size, smallSize / 2);
            if (!hasShape_) makeTexture(&Wish::shape, &Parts::shape, small);
            if (!hasDetail_) makeTexture(&Wish::detail, &Parts::detail, small);
            makeTexture(&Wish::shape, &Parts::shape, wish);
            makeTexture(&Wish::detail, &Parts::detail, wish);
        } catch (const std::exception& error) {
            problem = error.what();
        }
        {
            const std::lock_guard lock(mutex_);
            if (!problem.empty()) problem_ = problem;
            working_.reset();
        }
        news_();
    }
}

void Supply::makeTexture(NoiseRecipe Wish::*recipe, std::shared_ptr<const NoiseTexture> Parts::*texture, const Wish& wish) {
    std::optional<NoiseRecipe>& has = recipe == &Wish::shape ? hasShape_ : hasDetail_;
    if (cancel_ || has == wish.*recipe) return;
    auto made = std::make_shared<const NoiseTexture>(wish.*recipe, threads_, &cancel_);
    {
        const std::lock_guard lock(mutex_);
        if (cancel_) return;  // it is not complete
        parts_.*texture = std::move(made);
        has = wish.*recipe;
    }
    news_();
}

void Supply::makeField(const Wish& wish) {
    if (hasField_ && hasField_->sameField(wish)) return;
    std::shared_ptr<const HeightField> made;
    std::string problem;
    try {
        made = std::make_shared<const HeightField>(wish.terrainFile.empty() ? HeightField::hills(fieldSize, wish.seed, threads_) : HeightField::read(wish.terrainFile));
    } catch (const std::exception& error) {
        problem = error.what();
        // Without any ground there would be no picture.
        if (!hasField_) made = std::make_shared<const HeightField>(HeightField::hills(fieldSize, wish.seed, threads_));
    }
    {
        const std::lock_guard lock(mutex_);
        if (!problem.empty()) problem_ = problem;
        if (made) parts_.field = std::move(made);
    }
    if (problem.empty()) {
        hasField_ = wish;
    } else if (!hasField_) {
        hasField_ = wish;
        hasField_->terrainFile.clear();
    }
    news_();
}

}  // namespace nimbus
