#include "ColourOctree.h"

#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void ReadNode(std::istream& input, sa::ColourOctreeNode& node) {
    unsigned leaf{};
    input >> node.count >> leaf;
    node.leaf = leaf != 0;
    for (auto& child : node.children) { input >> child; }
    input >> node.red >> node.green >> node.blue;
}
bool Same(const sa::ColourOctreeNode& a, const sa::ColourOctreeNode& b) {
    return a.count == b.count && a.leaf == b.leaf && a.children == b.children &&
        a.red == b.red && a.green == b.green && a.blue == b.blue;
}
}

int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    try {
        std::ifstream input(argv[1]);
        if (!input) { throw std::runtime_error("Missing octree fixture"); }
        sa::ColourOctree tree;
        std::array<sa::OctreeColour,512> palette;
        unsigned steps{};
        char kind{};
        while (input >> kind) {
            ++steps;
            unsigned parameterCount{};
            input >> parameterCount;
            std::vector<std::int64_t> p(parameterCount);
            for (auto& value : p) { input >> value; }
            std::int32_t result = -2;
            if (kind == 'I' || kind == 'J') {
                if (kind == 'I') {
                    tree = sa::ColourOctree{};
                    tree.root.count = 99; tree.root.leaf = true;
                    tree.root.children.fill(13);
                    tree.root.red = tree.root.green = tree.root.blue = 0xabcdefu;
                }
                tree.InitPool(static_cast<std::size_t>(p.at(0)));
                if (kind == 'I') { tree.Construct(); }
            } else if (kind == 'T') {
                tree.level = 0; tree.failed = false;
                result = tree.InsertTree(static_cast<std::uint8_t>(p.at(0)),static_cast<std::uint8_t>(p.at(1)),
                                         static_cast<std::uint8_t>(p.at(2)));
            } else if (kind == 'R') {
                tree.level = 0; tree.reducible = -2; tree.number = static_cast<std::int32_t>(p.at(0));
                tree.ReduceTree();
            } else if (kind == 'K') {
                const auto index = static_cast<std::int32_t>(p.at(0));
                tree.Node(index).leaf = true; // inline Chop is caller preparation in both runners
                tree.RemoveChildren(index);
            } else if (kind == 'P') {
                tree.level = 0;
                palette.fill({0xcc,0xcc,0xcc,0xcc});
                tree.FillPalette(palette,static_cast<std::int32_t>(p.at(0)));
            } else if (kind == 'N') {
                result = tree.FindNearestColour(static_cast<std::uint8_t>(p.at(0)),static_cast<std::uint8_t>(p.at(1)),
                                                static_cast<std::uint8_t>(p.at(2)));
            } else if (kind == 'H') { result = tree.NoOfChildren(static_cast<std::int32_t>(p.at(0))); }
            else if (kind == 'E') { tree.Empty(static_cast<std::int32_t>(p.at(0))); }
            else if (kind == 'M') { tree.RemoveChildren(static_cast<std::int32_t>(p.at(0))); }
            else if (kind == 'D') { tree.Destroy(static_cast<std::int32_t>(p.at(0)),p.at(1) != 0); }
            else if (kind == 'C') { tree.Construct(static_cast<std::int32_t>(p.at(0))); }
            else if (kind == 'A') { result = tree.AllocateNode(); }
            else if (kind == 'B') {
                auto& node = tree.Node(static_cast<std::int32_t>(p.at(0)));
                node.count = static_cast<std::int32_t>(p.at(1)); node.leaf = true;
                node.red = static_cast<std::uint32_t>(p.at(2)); node.green = static_cast<std::uint32_t>(p.at(3));
                node.blue = static_cast<std::uint32_t>(p.at(4));
            } else if (kind == 'S') { tree.ShutdownPool(); }
            else { throw std::runtime_error("Unknown octree action"); }
            std::int32_t expectedResult{},capacity{},cursor{},level{},reducible{},number{};
            unsigned failed{};
            input >> expectedResult >> capacity >> cursor >> level >> failed >> reducible >> number;
            sa::ColourOctreeNode root;
            ReadNode(input,root);
            bool matches = result == expectedResult && tree.nodes.size() == static_cast<std::size_t>(capacity) &&
                tree.cursor == cursor && tree.level == level && tree.failed == (failed != 0) &&
                tree.reducible == reducible && tree.number == number && Same(tree.root,root);
            for (std::int32_t i = 0; i < capacity; ++i) {
                unsigned flag{},initialized{};
                input >> flag >> initialized;
                matches &= tree.flags.at(i) == flag && tree.initialized.at(i) == initialized;
                if (initialized) {
                    sa::ColourOctreeNode expected;
                    ReadNode(input,expected);
                    matches &= Same(tree.nodes.at(i),expected);
                }
            }
            if (kind == 'P') {
                for (const auto& colour : palette) {
                    for (const auto component : colour) {
                        unsigned expected{};
                        input >> expected;
                        matches &= component == expected;
                    }
                }
            }
            if (!input || !matches) {
                std::cerr << "Octree mismatch at step " << steps << " (" << kind << ")\n";
                return 1;
            }
        }
        if (!input.eof() || steps < 1000) { throw std::runtime_error("Incomplete octree fixture"); }
        std::cout << steps << " octree steps, pool/node/context state and full palettes, 0 mismatches\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
