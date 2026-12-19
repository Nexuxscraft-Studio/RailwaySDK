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
		if (U > 0 && U < E.Length)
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
			double Alpha = Centre ? 0.0 : std::atan2(K * Along, std::fma(-E.K0, Cross(T, Delta), 1.0));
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
	auto Refine = [&](double Lo, double Hi)
	{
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
		if (!Converged)
		{
			// A bracket can oscillate between adjacent doubles. Compare the
			// last proposal and both endpoints, retaining the lower u on ties.
			double Best = Lo;
			double Residual = std::abs(ProjectionSample(E, Q, Lo).Value);
			for (double V : {U, Hi})
			{
				const double R = std::abs(ProjectionSample(E, Q, V).Value);
				if (R < Residual)
				{
					Residual = R;
					Best = V;
				}
			}
			U = Best;
		}
		Report(U, false, Converged);
	};

	auto Search = [&](double Left, double Right)
	{
		double Lo = Left, Hi = Right;
		if (!TinyArc)
		{
			// In the left tangent frame g=f/cos(theta) has derivative
			// (cos(theta)+k*y)/cos²(theta). Its numerator has at most one
			// zero on a sign-constant curvature cell (MATHEMATICS §9).
			const double H = PlanHeading(E, Left);
			const FTrackVec2 Axis{std::cos(H), std::sin(H)};
			auto Numerator = [&](double U)
			{
				const double Y = Cross(Axis, PlanPosition(E, U) - Q);
				return std::fma(E.K0 + E.Rate * U, Y, std::cos(PlanHeading(E, U) - H));
			};
			const bool Rising = Numerator(Left) > 0;
			if (Rising != (Numerator(Right) > 0))
			{
				double A = Left, B = Right;
				for (int J = 0; J < 64; ++J)
				{
					const double M = A + (B - A) * 0.5;
					if (M == A || M == B) break;
					if ((Numerator(M) > 0) == Rising) A = M;
					else B = M;
				}
				if (Rising) Hi = A;
				else Lo = B;
			}
			else if (!Rising) return;
		}
		if (ProjectionSample(E, Q, Lo).Value < 0 && ProjectionSample(E, Q, Hi).Value >= 0)
			Refine(Lo, Hi);
	};

	const double Inflection = E.Rate == 0 ? 0 : -E.K0 / E.Rate;
	double Left = 0;
	for (std::size_t I = 1; I <= Steps; ++I)
	{
		const double Right = I == Steps ? E.Length : E.Length * static_cast<double>(I) / static_cast<double>(Steps);
		if (Left < Inflection && Inflection < Right)
		{
			Search(Left, Inflection);
			Left = Inflection;
		}
		Search(Left, Right);
		Left = Right;
	}
}
