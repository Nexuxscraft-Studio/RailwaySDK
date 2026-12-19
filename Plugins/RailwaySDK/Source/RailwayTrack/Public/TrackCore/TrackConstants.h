#pragma once

#include <array>
#include <limits>
#include <numbers>

namespace Railway::Track
{
inline constexpr double K_Pi = std::numbers::pi;
inline constexpr double K_StationAbsoluteTolerance = 1e-9; // m
inline constexpr double K_StationRelativeTolerance = 16 * std::numeric_limits<double>::epsilon();
inline constexpr double K_PositionGap = 1e-6; // m
inline constexpr double K_HeadingKink = 1e-9; // rad
inline constexpr double K_DistanceInverseTolerance = 1e-12; // relative, 1 m floor
inline constexpr int K_DistanceIterationLimit = 32;
inline constexpr double K_ClothoidHeadingLimit = 64.0; // rad per element
inline constexpr int K_ClothoidQuadratureOrder = 8;
inline constexpr double K_ClothoidHeadingBudget = 1.0; // rad per piece

// Gauss-Legendre on [-1, 1], ascending abscissae and corresponding weights.
static_assert(K_ClothoidQuadratureOrder == 8);
inline constexpr std::array<double, K_ClothoidQuadratureOrder> K_GL8Nodes {
	-0.96028985649753623168, -0.79666647741362674, -0.52553240991632899, -0.18343464249564980,
	 0.18343464249564980,  0.52553240991632899,  0.79666647741362674,  0.96028985649753623168
};
inline constexpr std::array<double, K_ClothoidQuadratureOrder> K_GL8Weights {
	0.10122853629037626, 0.22238103445337447, 0.31370664587788729, 0.36268378337836198,
	0.36268378337836198, 0.31370664587788729, 0.22238103445337447, 0.10122853629037626
};
inline constexpr std::array<double, 6> K_GL6Nodes {
	-0.93246951420315203, -0.66120938646626451, -0.23861918608319691,
	 0.23861918608319691,  0.66120938646626451,  0.93246951420315203
};
inline constexpr std::array<double, 6> K_GL6Weights {
	0.17132449237917035, 0.36076157304813861, 0.46791393457269105,
	0.46791393457269105, 0.36076157304813861, 0.17132449237917035
};
}
