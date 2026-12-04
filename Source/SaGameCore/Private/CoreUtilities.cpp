#include "CoreUtilities.h"

namespace sa {
// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// Core/KeyGen.cpp, Core/EntryInfoList.cpp and Maths/Quaternion.cpp (GPL-3.0).
std::uint32_t GetKey(const std::uint8_t* bytes, std::int32_t length) { // 0x53CED0
    std::uint32_t key=0xFFFFFFFFu;
    while (length > 0) { key=KeyByte(key,*bytes++); --length; }
    return key;
}
std::uint32_t AppendStringToKey(std::uint32_t key, const std::uint8_t* text) { // 0x53CF70
    while (*text) { key=KeyByte(key,*text++); }
    return key;
}
void FlushEntryInfoList(std::int32_t& head, std::span<EntryInfoLinks> nodes,
    const std::function<void(std::int32_t)>& release) { // 0x536E10
    auto current=head;
    while (current != -1) {
        const auto old=current;
        auto& node=nodes[static_cast<std::size_t>(old)];
        current=node.next;
        if (head==old) { head=node.next; }
        if (node.previous!=-1) { nodes[static_cast<std::size_t>(node.previous)].next=node.next; }
        if (node.next!=-1) { nodes[static_cast<std::size_t>(node.next)].previous=node.previous; }
        release(old);
    }
}
void QuaternionGetMatrix(const Quaternion& q, Matrix& m) { // 0x59C080
    const float x2=q.x+q.x,y2=q.y+q.y,z2=q.z+q.z;
    const float xx=q.x*x2,xy=q.x*y2,xz=q.x*z2,yy=q.y*y2,yz=q.y*z2,zz=q.z*z2;
    const float wx=q.w*x2,wy=q.w*y2,wz=q.w*z2;
    m.right={1.f-(yy+zz),xy+wz,xz-wy};
    m.forward={xy-wz,1.f-(xx+zz),yz+wx};
    m.up={xz+wy,yz-wx,1.f-(xx+yy)};
}
}
