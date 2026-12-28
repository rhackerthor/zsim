#include "interpreter.hpp"
#include "mlir_parser.hpp"

#include <cassert>
#include <iostream>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <top.mlir>\n";
        return 1;
    }

    try {
        auto graph = zsim::parse_hw_mlir(argv[1]);
        zsim::Interpreter sim(std::move(graph));
        sim.dump_graph(std::cout);

        std::cout << "\nTruth table:\n";
        for (uint64_t a = 0; a <= 1; ++a) {
            for (uint64_t b = 0; b <= 1; ++b) {
                sim.set_input("a", a);
                sim.set_input("b", b);
                sim.eval_comb();
                uint64_t f = sim.get_output("f");
                std::cout << "  a=" << a << ", b=" << b << " => f=" << f << "\n";
                assert(f == (a ^ b));
            }
        }
        std::cout << "PASS\n";
    } catch (const std::exception& e) {
        std::cerr << "[FAIL-FAST] " << e.what() << "\n";
        return 1;
    }
    return 0;
}
