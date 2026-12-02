#include "Train.h"
#include "CarEnvMap.h"
#include <bit>

namespace sa {
namespace {
std::int16_t PackCoordinate(float value) {
    const auto low = static_cast<std::uint16_t>(CarEnvMapFtol(value * 8.0f));
    return std::bit_cast<std::int16_t>(low);
}
}

// CTrainNode::CTrainNode, 0x6F5370.
void InitializeTrainNode(TrainNode& node) {
    node.lightingFound = false;
}

// CTrainNode::SetX, 0x6F5380.
void SetTrainNodeX(TrainNode& node, float value) { node.x = PackCoordinate(value); }
// CTrainNode::SetY, 0x6F53A0.
void SetTrainNodeY(TrainNode& node, float value) { node.y = PackCoordinate(value); }
// CTrainNode::SetZ, 0x6F53C0.
void SetTrainNodeZ(TrainNode& node, float value) { node.z = PackCoordinate(value); }

// CTrainNode::GetX, 0x6F53E0.
float GetTrainNodeX(const TrainNode& node) { return static_cast<float>(node.x) * 0.125f; }
// CTrainNode::GetY, 0x6F5400.
float GetTrainNodeY(const TrainNode& node) { return static_cast<float>(node.y) * 0.125f; }
// CTrainNode::GetZ, 0x6F5420.
float GetTrainNodeZ(const TrainNode& node) { return static_cast<float>(node.z) * 0.125f; }

// CTrainNode::GetPosn, 0x6F5440.
Vector3 GetTrainNodePosition(const TrainNode& node) {
    return {GetTrainNodeX(node), GetTrainNodeY(node), GetTrainNodeZ(node)};
}

// CTrainNode::SetDistanceFromStart, 0x6F5490: low word, not saturation.
void SetTrainNodeDistance(TrainNode& node, float value) {
    node.distance = static_cast<std::uint16_t>(CarEnvMapFtol(value * 3.0f));
}

// CTrainNode::GetDistanceFromStart, 0x6F54B0: unsigned word times the
// binary32 constant at 0x859040, rather than division by three.
float GetTrainNodeDistance(const TrainNode& node) {
    return static_cast<float>(node.distance) * std::bit_cast<float>(0x3EAAAAABu);
}

} // namespace sa
