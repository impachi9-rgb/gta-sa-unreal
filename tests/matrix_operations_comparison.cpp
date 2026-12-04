// Shared fixture comparison for tools/prepare_matrix_operations_oracle.py.
#include "MatrixPrimitives.h"
#include "OracleFixture.h"
#include <array>

namespace {
using Words = std::vector<std::int64_t>;
sa::MatrixPayload ReadPayload(const sa::oracle::Record& record, std::size_t& cursor) {
    sa::MatrixPayload payload;
    std::size_t metadata = 0;
    for (auto* v : {&payload.value.right, &payload.value.forward, &payload.value.up, &payload.value.position}) {
        v->x = record.F32(cursor++); v->y = record.F32(cursor++); v->z = record.F32(cursor++);
        payload.metadata[metadata++] = record.U32(cursor++);
    }
    return payload;
}
Words Snapshot(const sa::MatrixPayload& payload) {
    Words words;
    std::size_t metadata = 0;
    for (const auto* v : {&payload.value.right, &payload.value.forward, &payload.value.up, &payload.value.position}) {
        words.insert(words.end(), {sa::oracle::BitsOfFloat(v->x), sa::oracle::BitsOfFloat(v->y),
                                  sa::oracle::BitsOfFloat(v->z), payload.metadata[metadata++]});
    }
    return words;
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        sa::oracle::Mismatches report("matrix_operations");
        std::array<bool, 6> coverage{};
        for (const auto& record : sa::oracle::ReadFixture(argv[1])) {
            if (record.tag != "M") { report.Unknown(record); continue; }
            report.Case();
            const auto op = record.U32(0);
            if (op >= coverage.size()) throw std::runtime_error("invalid operation");
            coverage[op] = true;
            const bool alias = record.At(1) != 0, present = record.At(2) != 0;
            const float x = record.F32(5), y = record.F32(6), z = record.F32(7);
            std::size_t cursor = 8;
            sa::AttachedMatrix matrix;
            matrix.payload = ReadPayload(record, cursor);
            auto source = ReadPayload(record, cursor);
            auto& other = alias ? matrix.payload : source;
            const std::uint32_t resource = alias ? 31 : 23;
            if (present) matrix.attachment = op == 3 || op == 4 ? resource : 17;
            matrix.owner = record.U32(3);
            Words events;
            auto destroy = [&](std::uint32_t handle) {
                events.insert(events.end(), {handle, matrix.attachment.value_or(0), matrix.owner});
                const auto payload = Snapshot(matrix.payload);
                events.insert(events.end(), payload.begin(), payload.end());
            };
            switch (op) {
            case 0: sa::RotateMatrixX(matrix.payload, x); break;
            case 1: sa::RotateMatrix(matrix.payload, x, y, z); break;
            case 2: sa::ForceMatrixUpVector(matrix.payload, {x, y, z}); break;
            case 3: sa::UpdateAttachedMatrix(matrix, other); break;
            case 4: sa::UpdateAttachedRwMatrix(matrix, other); break;
            case 5: sa::AttachMatrix(matrix, resource, other, static_cast<std::uint8_t>(record.U32(4)), destroy); break;
            }
            auto check = [&](const Words& values, const char* field) {
                for (auto actual : values) report.Check(record, field, record.At(cursor++), actual);
            };
            check(Snapshot(matrix.payload), "matrix"); check(Snapshot(source), "source");
            report.Check(record, "attachment", record.At(cursor++), matrix.attachment.value_or(0));
            report.Check(record, "owner", record.At(cursor++), matrix.owner);
            report.Check(record, "release words", record.At(cursor++), events.size());
            check(events, "release observation");
            if (cursor != record.values.size()) throw std::runtime_error("unexpected fixture length");
        }
        for (bool seen : coverage) if (!seen) throw std::runtime_error("missing function coverage");
        return report.Finish();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "matrix_operations: %s\n", error.what()); return 1;
    }
}
