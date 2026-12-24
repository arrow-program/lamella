#include <windows.h>
#include <iostream>
#include <stdexcept>
#include <map>
#include <string>
#include <vector>
struct D { const char *n; ~D() { std::cout << "~" << n << " "; } };
static int deep(int n) { D d{"d"}; if (!n) throw std::runtime_error("deep"); return deep(n - 1) + 1; }
int main() {
    try { deep(3); } catch (const std::exception &e) { std::cout << "caught " << e.what() << std::endl; }
    try { std::vector<int> v(3); v.at(9) = 1; } catch (const std::out_of_range &) { std::cout << "out_of_range" << std::endl; }
    try { try { throw 42; } catch (int i) { throw std::string("re") + std::to_string(i); } } catch (std::string &s) { std::cout << s << std::endl; }
    std::map<std::string, double> m{{"pi", 3.14159}, {"e", 2.71828}}; for (auto &[k, v] : m) std::cout << k << "=" << v << " "; std::cout << std::endl;
}
