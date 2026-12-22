#include "ImportCore/TextGrid.h"
#include <charconv>
#include <algorithm>
#include <cmath>

namespace Railway::Geo
{
namespace
{
using View = std::string_view;
View Token(View& S, View Separators = " \t\r")
{
    auto Start = S.find_first_not_of(Separators);
    if (Start == View::npos) { S = {}; return {}; }
    S.remove_prefix(Start);
    auto End = S.find_first_of(Separators);
    auto T = S.substr(0, End);
    S.remove_prefix(T.size());
    return T;
}
bool Number(View S, double& V)
{
    if (S.starts_with('+')) S.remove_prefix(1);
    if (S.empty()) return false;
    auto R = std::from_chars(S.data(), S.data()+S.size(), V);
    return R.ec == std::errc{} && R.ptr == S.data()+S.size() && std::isfinite(V);
}
bool EqualKey(View S, View KeyName)
{
    if (S.size()!=KeyName.size()) return false;
    for (size_t I=0; I<S.size(); ++I)
        if ((S[I]>='A' && S[I]<='Z' ? S[I]+32 : S[I]) != KeyName[I]) return false;
    return true;
}
}
bool ReadTextGrid(View Bytes, bool XYZ, const FTextGridOptions& O, FRasterGrid& Out, std::string& Error)
{
    Error.clear();
    auto Fail = [&](const char* Why){ Error = Why; return false; };
    auto Cancelled = [&]{ return O.Cancel && O.Cancel(); };
    if (Cancelled()) return Fail("Cancelled");
    if (Bytes.starts_with("\xef\xbb\xbf")) Bytes.remove_prefix(3);
    FRasterGrid G{};
    const size_t Limit = std::min<size_t>(16000000,O.MaxCells);
    if (!XYZ)
    {
        constexpr View Keys[]{"ncols","nrows","xllcorner","yllcorner","cellsize","nodata_value","xllcenter","yllcenter"};
        double H[8]{};
        unsigned Mask=0;
        while (!Bytes.empty())
        {
            View Before=Bytes, Line=Token(Bytes,"\n"), Key=Token(Line);
            if (Key.empty()) continue;
            unsigned I=0;
            while (I<8 && !EqualKey(Key,Keys[I])) ++I;
            if (I==8) { Bytes=Before; break; }
            if ((Mask & (1u<<I)) || !Number(Token(Line),H[I]) || !Token(Line).empty())
                return Fail("Invalid or duplicate ASC header");
            Mask |= 1u<<I;
        }
        const bool Centre = (Mask & ~32u)==211u;
        if ((!Centre && (Mask & ~32u)!=31u) || H[4]<=0) return Fail("Incomplete ASC header or invalid cellsize");
        if (H[0]<2 || H[1]<2 || H[0]!=std::floor(H[0]) || H[1]!=std::floor(H[1]) || H[0]*H[1]>double(Limit))
            return Fail("Invalid ASC dimensions or cell budget exceeded");
        G.Width=int(H[0]); G.Height=int(H[1]);
        G.Convention=Centre ? ESampleConvention::PixelIsPoint : ESampleConvention::PixelIsArea;
        G.Origin={H[Centre?6:2], H[Centre?7:3]+(G.Height-int(Centre))*H[4]};
        G.Column={H[4],0}; G.Row={0,-H[4]};
        if (Mask&32) G.NoData=H[5];
        G.Values.reserve(G.Width*G.Height); G.Valid.reserve(G.Width*G.Height);
        int R=0;
        while (!Bytes.empty())
        {
            if (Cancelled()) return Fail("Cancelled");
            View Line=Token(Bytes,"\n");
            int C=0;
            for (View T=Token(Line); !T.empty(); T=Token(Line))
            {
                double V;
                if (++C>G.Width || R>=G.Height || !Number(T,V)) return Fail("Invalid ASC sample or excess data");
                G.Values.push_back(V); G.Valid.push_back(V!=G.NoData);
            }
            if (C && C!=G.Width) return Fail("Short ASC row");
            if (C) ++R;
        }
        if (R!=G.Height) return Fail("Missing ASC rows");
    }
    else
    {
        if (std::min({O.X,O.Y,O.Z})<0 || O.X==O.Y || O.Y==O.Z || O.X==O.Z)
            return Fail("Invalid XYZ column mapping");
        // Infer lattice spacing from the nearest distinct coordinate above each minimum.
        double X0=INFINITY,Y0=INFINITY,X1=-INFINITY,Y1=-INFINITY,DX=INFINITY,DY=INFINITY;
        size_t Count=0;
        for (int Pass=0; Pass<3; ++Pass)
        {
            View Rest=Bytes;
            size_t N=0;
            while (!Rest.empty())
            {
                if (!(N%4096) && Cancelled()) return Fail("Cancelled");
                View Line=Token(Rest,"\n");
                double X=0,Y=0,Z=0;
                int C=0;
                for (View T=Token(Line); !T.empty(); T=Token(Line))
                {
                    if ((C==O.X && !Number(T,X)) || (C==O.Y && !Number(T,Y)) || (C==O.Z && !Number(T,Z)))
                        return Fail("Invalid XYZ number");
                    ++C;
                }
                if (!C) continue;
                if (C<=std::max({O.X,O.Y,O.Z}) || ++N>Limit) return Fail("Missing XYZ column or cell budget exceeded");
                if (!Pass)
                {
                    X0=std::min(X0,X); Y0=std::min(Y0,Y);
                    X1=std::max(X1,X); Y1=std::max(Y1,Y);
                }
                else if (Pass==1)
                {
                    if (X>X0) DX=std::min(DX,X-X0);
                    if (Y>Y0) DY=std::min(DY,Y-Y0);
                }
                else
                {
                    double U=(X-X0)/DX,V=(Y1-Y)/DY;
                    double I=std::round(U),J=std::round(V);
                    if (!(I>=0 && I<G.Width && J>=0 && J<G.Height && std::abs(U-I)<1e-7 && std::abs(V-J)<1e-7))
                        return Fail("Irregular XYZ lattice");
                    size_t Index=size_t(J)*G.Width+size_t(I);
                    if (G.Valid[Index]) return Fail("Duplicate XYZ point");
                    G.Values[Index]=Z; G.Valid[Index]=1;
                }
            }
            if (!Pass) Count=N;
            if (Pass==1)
            {
                double W=1+std::round((X1-X0)/DX), H=1+std::round((Y1-Y0)/DY);
                if (!(W>=2 && H>=2 && W*H<=double(Limit))) return Fail("Degenerate or oversized XYZ lattice");
                if (W*H>double(Count)) return Fail("Missing or irregular XYZ points");
                G.Width=int(W); G.Height=int(H);
                G.Origin={X0,Y1}; G.Column={DX,0}; G.Row={0,-DY};
                G.Convention=ESampleConvention::PixelIsPoint;
                G.Values.resize(size_t(W*H)); G.Valid.resize(G.Values.size());
            }
        }
    }
    if (!G.IsValid() || std::find(G.Valid.begin(),G.Valid.end(),1)==G.Valid.end()) return Fail("Invalid or empty raster");
    Out=std::move(G);
    return true;
}
}
