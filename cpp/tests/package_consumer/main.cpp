#include <layerprocgen/samples/simple_layers.hpp>
#include <layerprocgen/version.hpp>

#include <iostream>

int main() {
    const auto libraryVersion = runevision::layerprocgen::version();
    if (libraryVersion.empty()) return 1;

    runevision::layerprocgen::samples::PointsLayer points;
    auto request = points.request({{0, 0}, {256, 256}}, 0);
    const auto generated = points.pointsInBounds({{0, 0}, {256, 256}});
    if (generated.size() != 3) return 2;
    request.release();

    std::cout << "LayerProCGen " << libraryVersion << " sample_points="
              << generated.size() << '\n';
    return 0;
}
