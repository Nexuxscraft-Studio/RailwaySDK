// Included in Railway::Track. The caller handles both boundaries and all filters.
struct FProjectionSample
{
	double Value, Derivative;
};

static FProjectionSample ProjectionSample(const FHorizontalElement& E, const FTrackVec2& Q, double U)
{
	const double Heading = PlanHeading(E, U);
	const FTrackVec2 T{std::cos(Heading), std::sin(Heading)};
	const auto Delta = PlanPosition(E, U) - Q;
	return {Dot(Delta, T), 1.0 + (E.K0 + E.Rate * U) * Cross(T, Delta)};
}

static bool IsArcCentre(const FHorizontalElement& E, const FTrackVec2& Q)
{
	if (E.Type != EHorizontalElementType::Arc) return false;
	const FTrackVec2 Right{-std::sin(E.StartHeading), std::cos(E.StartHeading)};
	const auto Delta = Q - (E.StartPos + Right * (1.0 / E.K0));
	return std::hypot(Delta.X, Delta.Y) <= K_StationAbsoluteTolerance;
}

template<class F>
static void FindInterior(const FHorizontalElement& E, const FTrackVec2& Q, double Lower, double Upper, F Emit)
{
	auto Report = [&](double U, bool Ambiguous, bool Converged)
	{
		if (U > K_StationAbsoluteTolerance && U < E.Length - K_StationAbsoluteTolerance)
			Emit(U, Ambiguous, Converged);
	};

	const FTrackVec2 T{std::cos(E.StartHeading), std::sin(E.StartHeading)};
	const auto Delta = Q - E.StartPos;
	const double Along = Dot(Delta, T);
	if (E.Type == EHorizontalElementType::Straight)
	{
		Report(Along, false, true);
		return;
	}

	if (E.Type == EHorizontalElementType::Arc)
	{
		const double K = std::abs(E.K0);
		const double Sweep = K * E.Length;
		const bool Centre = IsArcCentre(E, Q);
		if (Centre || Sweep > 1e-6)
		{
			// Travel-oriented radius components scaled by |k|, avoiding a distant centre.
			double Alpha = Centre ? 0.0 : std::atan2(K * Along, 1.0 - E.K0 * Cross(T, Delta));
			if (Alpha < 0) Alpha += 2 * K_Pi;
			// Include one guard turn on each side for rounding at a window edge.
			const double Begin = std::max(0.0, std::floor(K * Lower / (2 * K_Pi)) - 1);
			const double End = std::ceil(K * Upper / (2 * K_Pi)) + 1;
			for (double N = Begin; N <= End; ++N)
			{
				const double Angle = Alpha + (2 * K_Pi) * N;
				if (Angle >= Sweep) break;
				Report(Angle / K, Centre, true);
				if (N + 1 == N) break;
			}
			return;
		}
	}

	// A tiny arc has at most one rising crossing. Clothoid knots are uniform
	// with a heading budget of one radian, so quarter pieces meet the 0.25 limit.
	const bool TinyArc = E.Type == EHorizontalElementType::Arc;
	const std::size_t Steps = TinyArc ? 1 : 4 * (E.Knots.size() - 1);
	double Left = 0;
	double Previous = ProjectionSample(E, Q, Left).Value;
	for (std::size_t I = 1; I <= Steps; ++I)
	{
		const double Right = I == Steps ? E.Length : E.Length * static_cast<double>(I) / static_cast<double>(Steps);
		const double Current = ProjectionSample(E, Q, Right).Value;
		if (Previous < 0 && Current >= 0)
		{
			double Lo = Left, Hi = Right;
			double U = TinyArc ? std::clamp(Along, Lo, Hi) : (Lo + Hi) * 0.5;
			bool Converged = false;
			for (int Iteration = 0; Iteration < 50; ++Iteration)
			{
				const auto Sample = ProjectionSample(E, Q, U);
				if (Sample.Value == 0)
				{
					Converged = true;
					break;
				}
				if (Sample.Value < 0) Lo = U;
				else Hi = U;
				double Next = (Lo + Hi) * 0.5;
				if (Sample.Derivative > 0)
				{
					const double Newton = U - Sample.Value / Sample.Derivative;
					if (Newton >= Lo && Newton <= Hi) Next = Newton;
				}
				Converged = std::abs(Next - U) <= 1e-10;
				U = Next;
				if (Converged) break;
			}
			Report(U, false, Converged);
		}
		Left = Right;
		Previous = Current;
	}
}
