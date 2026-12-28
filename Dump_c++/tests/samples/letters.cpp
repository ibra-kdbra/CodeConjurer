// C names that are also the codes of types in mangled names.
extern "C" {
#define ONE(name) int name() { return __LINE__; }
ONE(a) ONE(b) ONE(c) ONE(d) ONE(e) ONE(f) ONE(g) ONE(h) ONE(i) ONE(j) ONE(k) ONE(l) ONE(m)
ONE(n) ONE(o) ONE(p) ONE(q) ONE(r) ONE(s) ONE(t) ONE(u) ONE(v) ONE(w) ONE(x) ONE(y) ONE(z)
ONE(Pc) ONE(St) ONE(Sa) ONE(Dn) ONE(PKc)
}
int real(char) { return 0; }
