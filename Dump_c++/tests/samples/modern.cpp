// C++20 with constraints in the names.
template <typename T>
concept Small = sizeof(T) < 9;

template <typename T>
    requires Small<T>
struct Cell {
    virtual void hold(T);
};
template <typename T>
    requires Small<T>
void Cell<T>::hold(T) {}
template struct Cell<int>;

template <Small T>
void constrained(T) requires(sizeof(T) > 1) {}
template void constrained<long>(long);
