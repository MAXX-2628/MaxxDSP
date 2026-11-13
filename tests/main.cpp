#include "framework/TestFramework.hpp"

int main() {
    std::cout << "========================================\n";
    std::cout << "       MaxxDSP Test Suite Runner        \n";
    std::cout << "========================================\n\n";

    return maxxdsp::test::TestRegistry::instance().runAll();
}
