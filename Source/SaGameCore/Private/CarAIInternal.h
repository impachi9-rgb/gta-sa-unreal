#pragma once

// Helpers CarAI.cpp defines and the mission steering (CarAIMission.cpp) shares with it.
namespace sa::car_ai_detail {

constexpr float kPi = 3.1415927f;
constexpr float kTwoPi = 6.2831855f;
constexpr float kHalfPi = 1.5707964f;
constexpr float kThreeHalfPi = 4.712389f;

// CGeneral::GetATanOfXY (0x53CC70) as the x87 leaves it (CarAI.cpp).
double GetATanOfXYWide(float x, float y);
// The same angle stored to a float.
float GetATanOfXY(float x, float y);

}
