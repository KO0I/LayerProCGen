#include <layerprocgen/version.hpp>

#include <iostream>

int main() {
    const auto library_version = runevision::layerprocgen::version();
    if (library_version.empty()) {
        return 1;
    }

    std::cout << "LayerProCGen " << library_version << '\n';
    return 0;
}