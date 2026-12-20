// Validation tool for Build 005.1 (not SDK code). Uses PROJ as an independent oracle for
// Docs/RailwayGeo/Reference/geo_reference.py. Input lines: id lat lon h zone lat0 lon0 h0 k0 (degrees, metres).
// Output per point: id X Y Z  E N  convergence_deg scale  e_tm n_tm  E_topo N_topo U_topo  E_epsg N_epsg
#include <proj.h>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
PJ* Make(PJ_CONTEXT* Ctx, const std::string& Def)
{
	PJ* P = proj_create(Ctx, Def.c_str());
	if (!P)
	{
		std::fprintf(stderr, "proj_create failed: %s\n", Def.c_str());
	}
	return P;
}

PJ_COORD Fwd(PJ* P, double LonDeg, double LatDeg, double H)
{
	return proj_trans(P, PJ_FWD, proj_coord(proj_torad(LonDeg), proj_torad(LatDeg), H, 0));
}
} // namespace

int main(int Argc, char** Argv)
{
	if (Argc < 3)
	{
		std::fprintf(stderr, "usage: GeoProjProbe <points.txt> <proj-data-dir>\n");
		return 2;
	}
	PJ_CONTEXT* Ctx = proj_context_create();
	const char* Paths[] = {Argv[2]};
	proj_context_set_search_paths(Ctx, 1, Paths);
	proj_context_set_enable_network(Ctx, 0);
	std::printf("# PROJ %d.%d.%d\n", PROJ_VERSION_MAJOR, PROJ_VERSION_MINOR, PROJ_VERSION_PATCH);
	for (const char* Key : {"EPSG.VERSION", "EPSG.DATE", "PROJ_DATA.VERSION"})
	{
		const char* Value = proj_context_get_database_metadata(Ctx, Key);
		std::printf("# %s %s\n", Key, Value ? Value : "unknown");
	}

	std::ifstream In(Argv[1]);
	std::string Line;
	int Failures = 0;
	while (std::getline(In, Line))
	{
		std::istringstream S(Line);
		std::string Id;
		double Lat, Lon, H, Lat0, Lon0, H0, K0;
		int Zone;
		if (!(S >> Id >> Lat >> Lon >> H >> Zone >> Lat0 >> Lon0 >> H0 >> K0))
		{
			continue;
		}
		const std::string South = Lat < 0 ? " +south" : "";
		PJ* Cart = Make(Ctx, "+proj=cart +ellps=GRS80");
		PJ* Utm = Make(Ctx, "+proj=utm +zone=" + std::to_string(Zone) + South + " +ellps=GRS80");
		char Buf[512];
		std::snprintf(Buf, sizeof(Buf), "+proj=tmerc +lat_0=%.17g +lon_0=%.17g +k_0=%.17g +x_0=0 +y_0=0 +ellps=GRS80", Lat0, Lon0, K0);
		PJ* Tm = Make(Ctx, Buf);
		std::snprintf(Buf, sizeof(Buf),
			"+proj=pipeline +step +proj=cart +ellps=GRS80 +step +proj=topocentric +ellps=GRS80 +lat_0=%.17g +lon_0=%.17g +h_0=%.17g",
			Lat0, Lon0, H0);
		PJ* Topo = Make(Ctx, Buf);
		// Registry path: ETRS89 geographic -> ETRS89 / UTM zone from proj.db (EPSG:258xx exists for zones 28-38 only).
		PJ* Epsg = nullptr;
		const bool bEpsgEligible = Lat > 0 && Zone >= 28 && Zone <= 38;
		if (bEpsgEligible)
		{
			const std::string Target = "EPSG:258" + std::to_string(Zone);
			PJ* Raw = proj_create_crs_to_crs(Ctx, "EPSG:4258", Target.c_str(), nullptr);
			Epsg = Raw ? proj_normalize_for_visualization(Ctx, Raw) : nullptr;
			proj_destroy(Raw);
		}
		if (bEpsgEligible && !Epsg)
		{
			std::fprintf(stderr, "registry operation EPSG:4258 -> EPSG:258%d unavailable (proj.db search path?)\n", Zone);
			++Failures;
		}
		if (!Cart || !Utm || !Tm || !Topo)
		{
			++Failures;
			continue;
		}
		const PJ_COORD C = Fwd(Cart, Lon, Lat, H);
		const PJ_COORD U = Fwd(Utm, Lon, Lat, 0);
		const PJ_FACTORS F = proj_factors(Utm, proj_coord(proj_torad(Lon), proj_torad(Lat), 0, 0));
		const PJ_COORD T = Fwd(Tm, Lon, Lat, 0);
		const PJ_COORD E = Fwd(Topo, Lon, Lat, H);
		double Ee = NAN, Ne = NAN;
		if (Epsg)
		{
			const PJ_COORD R = proj_trans(Epsg, PJ_FWD, proj_coord(Lon, Lat, 0, 0)); // normalized: lon, lat in degrees
			Ee = R.xy.x;
			Ne = R.xy.y;
		}
		// PROJ meridian_convergence: angle from true north to grid north, positive for points east of the CM.
		std::printf("%s %.10f %.10f %.10f %.10f %.10f %.14f %.17f %.10f %.10f %.10f %.10f %.10f %.10f %.10f\n", Id.c_str(),
			C.xyz.x, C.xyz.y, C.xyz.z, U.xy.x, U.xy.y, proj_todeg(F.meridian_convergence), F.meridional_scale,
			T.xy.x, T.xy.y, E.xyz.x, E.xyz.y, E.xyz.z, Ee, Ne);
		proj_destroy(Cart);
		proj_destroy(Utm);
		proj_destroy(Tm);
		proj_destroy(Topo);
		proj_destroy(Epsg);
	}
	proj_context_destroy(Ctx);
	return Failures == 0 ? 0 : 1;
}
