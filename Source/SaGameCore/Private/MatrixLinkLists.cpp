#include "MatrixLinkLists.h"
#include <cassert>
#include <limits>

namespace sa {
namespace {
MatrixListLinks& Links(MatrixLinkLists& state, std::int32_t handle) {
    assert(handle >= 0);
    return handle < 6 ? state.sentinels[handle] : state.storage.elements[handle - 6];
}
const MatrixListLinks& Links(const MatrixLinkLists& state, std::int32_t handle) {
    assert(handle >= 0);
    return handle < 6 ? state.sentinels[handle] : state.storage.elements[handle - 6];
}
void Prepend(MatrixLinkLists& state, std::int32_t element, std::int32_t head) {
    InsertMatrixLink(state,head,element);
}
void Move(MatrixLinkLists& state, std::int32_t element, std::int32_t head) {
    assert(element >= 6);
    RemoveMatrixLink(state,element);
    Prepend(state, element, head);
}
std::optional<std::int32_t> Add(MatrixLinkLists& state, std::int32_t head) {
    const auto element = state.sentinels[4].next;
    if (element == 5) return std::nullopt;
    Move(state, element, head);
    return element;
}
}

// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Core/Placeable.cpp (GPL-3.0).
void InsertMatrixLink(MatrixLinkLists& state,std::int32_t after,std::int32_t element) { // 0x54E8F0
    auto& node=Links(state,element);
    node.next=Links(state,after).next;
    Links(state,node.next).previous=element;
    node.previous=after;
    Links(state,after).next=element;
}
void RemoveMatrixLink(MatrixLinkLists& state,std::int32_t element) { // 0x54E910
    const auto& node=Links(state,element);
    Links(state,node.next).previous=node.previous;
    Links(state,node.previous).next=node.next;
}

// CMatrixLinkList::Init, 0x54F0D0. Native matrix construction stays with the host.
void InitializeMatrixLists(MatrixLinkLists& state, std::int32_t capacity, const MatrixListServices& services) {
    assert(capacity >= 0 && capacity <= std::numeric_limits<std::int32_t>::max() - 6);
    auto storage = services.allocate(capacity);
    assert(storage.elements.size() >= static_cast<std::size_t>(capacity));
    assert(storage.resource || capacity == 0);
    storage.elements = storage.elements.first(static_cast<std::size_t>(capacity));
    if (storage.resource) {
        for (std::int32_t index = 0; index < capacity; ++index) services.construct(index + 6);
    }
    state.sentinels[0].next = 1;
    state.sentinels[4].next = 5;
    state.storage = storage;
    state.sentinels[1].previous = 0;
    state.sentinels[2].next = 3;
    state.sentinels[3].previous = 2;
    state.sentinels[5].previous = 4;
    for (auto index = capacity; index > 0; --index) Prepend(state, index + 5, 4);
}

// CMatrixLinkList::Shutdown, 0x54E990. Sentinel links are deliberately retained.
void ShutdownMatrixLists(MatrixLinkLists& state, const MatrixListServices& services) {
    if (state.storage.resource) {
        for (auto index = state.storage.elements.size(); index > 0; --index)
            services.destroy(static_cast<std::int32_t>(index) + 5);
        services.release(*state.storage.resource);
    }
    state.storage = {};
}

// GetNumUsed1 0x54EB30, GetNumUsed2 0x54EB50, GetNumFree 0x54EB10.
std::int32_t CountMatrixList(const MatrixLinkLists& state, std::int32_t list) {
    assert(list >= 0 && list < 3);
    const auto head = list * 2;
    std::int32_t count = 0;
    for (auto node = Links(state, head).next; node != head + 1; node = Links(state, node).next) ++count;
    return count;
}
// CMatrixLinkList::AddToList1, 0x54E9D0; AddToList2, 0x54EA10.
std::optional<std::int32_t> AddMatrixToList1(MatrixLinkLists& state) { return Add(state, 0); }
std::optional<std::int32_t> AddMatrixToList2(MatrixLinkLists& state) { return Add(state, 2); }
// CMatrixLinkList::MoveToList1, 0x54EA60.
void MoveMatrixToList1(MatrixLinkLists& state, std::int32_t element) { Move(state, element, 0); }
// CMatrixLinkList::MoveToList2, 0x54EA90.
void MoveMatrixToList2(MatrixLinkLists& state, std::int32_t element) { Move(state, element, 2); }
// CMatrixLinkList::MoveToFreeList, 0x54EAD0.
void MoveMatrixToFreeList(MatrixLinkLists& state, std::int32_t element) { Move(state, element, 4); }
}
