#include <iostream>
#include <string_view>

namespace {
constexpr std::string_view version = "0.1.0-alpha";
}

int main(int argc, char* argv[]) {
    if (argc > 1 && std::string_view(argv[1]) == "--version") {
        std::cout << "Gamma Installer " << version << '\n';
        return 0;
    }

    if (argc > 1 && std::string_view(argv[1]) == "--help") {
        std::cout
            << "Gamma Installer " << version << '\n'
            << "Independent Linux installation framework\n\n"
            << "Usage: gamma-installer [--version] [--help]\n";
        return 0;
    }

    std::cout
        << "Gamma Installer " << version << '\n'
        << "Independent Linux Installation Framework\n"
        << "Runtime detection: not implemented yet\n"
        << "Installation mode: simulation-only foundation\n";

    return 0;
}
