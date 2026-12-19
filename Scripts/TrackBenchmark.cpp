#include "AlignmentBuilderTests.inl"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <numeric>
#include <random>
#include <thread>

using namespace Railway::Track;
using Clock = std::chrono::steady_clock;
std::atomic_size_t Live, Calls;
struct alignas(std::max_align_t) Header { size_t Size; };
void* operator new(size_t N)
{
    if (N > SIZE_MAX - sizeof(Header)) throw std::bad_alloc();
    auto P = static_cast<Header*>(std::malloc(sizeof(Header)+N));
    if (!P) throw std::bad_alloc();
    P->Size=N;
    Live+=N;
    ++Calls;
    return P+1;
}
void operator delete(void* Ptr) noexcept
{
    if (!Ptr) return;
    auto P=static_cast<Header*>(Ptr)-1;
    Live-=P->Size;
    std::free(P);
}
void operator delete(void* Ptr,size_t) noexcept { ::operator delete(Ptr); }

void Require(bool Ok)
{
    if (!Ok) { std::fprintf(stderr,"Benchmark validation failed\n"); std::exit(1); }
}
auto Checked(auto R) { Require(R.IsOk()); return R.Value; }

auto Make(int N)
{
    auto D=Tests::BuilderFixture(N*20.);
    D.Profile.back().Elevation=N*.2;
    D.Cant.back()={N*20.,.05};
    D.Horizontal.clear();
    using T=EHorizontalElementType;
    for (unsigned I=0; I<unsigned(N); ++I)
    {
        double K=(I%8<4 ? .001 : -.001);
        unsigned J=I%4;
        D.Horizontal.push_back({{1,I+1},J==0?T::Straight:J==2?T::Arc:T::Clothoid,
            20,J>=2?K:0,J==1||J==2?K:0,{},0});
    }
    return D;
}
auto Build(const FTrackAlignmentDesc& D)
{
    FTrackBuildReport R;
    auto A=FTrackAlignmentBuilder::Build(D,{},R);
    Require(A && !R.HasErrors());
    return A;
}
void Measure(const char* Name,auto Query,int Batch=1000,int Samples=1000)
{
    std::vector<double> Times(Samples);
    double Sum=0;
    for(int I=0;I<Batch;++I) Sum+=Query(I);
    size_t Start=Calls.load();
    for(int J=0;J<Samples;++J)
    {
        auto T=Clock::now();
        for(int I=0;I<Batch;++I) Sum+=Query(J*Batch+I);
        Times[J]=std::chrono::duration<double,std::nano>(Clock::now()-T).count()/Batch;
    }
    auto Alloc=Calls.load()-Start;
    std::sort(Times.begin(),Times.end());
    double Mean=std::accumulate(Times.begin(),Times.end(),0.)/Samples;
    Require(std::isfinite(Sum));
    std::printf("%s %.2f %.2f %.2f %.2f %.2f %.0f %zu %.7g\n",Name,Mean,
        (Times[Samples/2-1]+Times[Samples/2])*.5,Times[Samples*95/100-1],Times[Samples*99/100-1],
        Times.back(),1e9/Mean,Alloc,Sum);
    std::fflush(stdout);
}
int main(int argc,char**)
{
    std::printf("MSVC %d\n",_MSC_FULL_VER);
    auto D=Make(10000);
    auto A=Build(D);
    FTrackProjection P[8];
    int Count;
    std::vector<FTrackVec3> Points;
    for(int I=0;I<10000;++I)
        Points.push_back(Checked(A->EvaluateReferencePosition(FStation(20.*I+10))));
    Measure("global_mixed",[&](int I){
        FStation S(20.*I+10);
        auto Point=Points[I];
        Require(A->ProjectPoint(Point,{},P,Count)==ETrackStatus::Ok && Count==1);
        Require(std::abs(P[0].Station-S)<1e-8);
        return P[0].Station.Value;
    },10,1000);
    std::puts("Global recovery passed");
    if (argc==1)
    Measure("global",[&](int I){
        Require(A->ProjectPoint({1.+I%18,1,0},{},P,Count)==ETrackStatus::Ok && Count==1);
        return P[0].Station.Value;
    });
    std::printf("horizontal/knot/profile/cant %zu %zu %zu %zu\n",sizeof(FHorizontalElement),sizeof(FClothoidKnot),sizeof(FProfileElement),sizeof(FCantInterval));
    std::mt19937 Gen(310);
    std::vector<double> Random(1000000);
    for(auto& S:Random) S=Gen()/4294967296.;
    for(int N:{50,500,2500,5000,10000})
    {
        auto Desc=Make(N);
        auto Base=Live.load();
        {
            auto Track=Build(Desc);
            std::printf("%d elements %zu bytes\n",N,Live.load()-Base);
            Measure("lookup",[&](int I){return Checked(Track->FindElementAtStation(FStation(Random[I]*20*N))).Index;});
            Measure("build_release",[&](int){return Build(Desc)->GetHorizontalLength();},1,100);
        }
        Require(Base==Live.load());
    }
    FTrackCursor Cursor;
    auto Frame=[&](double S){return Checked(A->EvaluateTrackFrame(FStation(S),ETrackSide::After,EOutOfRangePolicy::Reject,&Cursor)).Origin.X;};
    Measure("straight",[&](int I){return Frame(Random[I]*20);});
    Measure("clothoid",[&](int I){return Frame(20+Random[I]*20);});
    Measure("arc",[&](int I){return Frame(40+Random[I]*20);});
    Measure("cursor",[&](int I){return Frame(I*.2);});
    Measure("sequential",[&](int I){return Checked(A->EvaluateTrackFrame(FStation(I*.2))).Origin.X;});
    Measure("random",[&](int I){return Checked(A->EvaluateTrackFrame(FStation(Random[I]*200000))).Origin.X;});
    Measure("boundary",[&](int I){return Checked(A->FindElementAtStation(FStation((I%10000)*20.))).Index;});
    Measure("profile",[&](int I){return Checked(A->EvaluateElevation(FStation(I*.2)));});
    Measure("cant",[&](int I){return Checked(A->EvaluateCant(FStation(I*.2))).Angle;});
    Measure("left",[&](int I){return Checked(A->EvaluateLeftRail(FStation(I*.2))).X;});
    Measure("right",[&](int I){return Checked(A->EvaluateRightRail(FStation(I*.2))).X;});
    Measure("distance",[&](int I){return Checked(A->StationToDistance(FStation(I*.2))).Value;});
    Measure("inverse",[&](int I){return Checked(A->DistanceToStation(FTrackDistance(I*.2))).Value;});
    auto Q=Checked(A->EvaluateReferencePosition(FStation(30)));
    for(double W:{9.,20.})
        Measure(W==9?"single":"near",[&](int){
            Require(A->ProjectPointNear(Q,FStation(30),W,{},P,Count,&Cursor)==ETrackStatus::Ok && Count==1);
            Require(std::abs(P[0].Station.Value-30)<1e-8);
            return P[0].Station.Value;
        });
    Measure("reject",[&](int){
        Require(A->ProjectPointNear({10,5,0},FStation(10),9,{1},P,Count)==ETrackStatus::NoCandidate);
        return Count;
    });
    auto Loop=Tests::BuilderFixture(200+20*std::numbers::pi);
    using Type=EHorizontalElementType;
    Loop.Horizontal={{{1,1},Type::Straight,100},{{1,2},Type::Arc,20*std::numbers::pi,.05,.05},{{1,3},Type::Straight,100}};
    auto Hairpin=Build(Loop);
    Measure("ambiguous",[&](int){
        Require(Hairpin->ProjectPoint({50,20,0},{25},P,Count)==ETrackStatus::Ok && Count==2);
        return P[1].Station.Value;
    });

    auto Read=[&]{
        FTrackCursor C;
        double Sum=0;
        for(int I=0;I<1000000;++I)
        {
            FStation S(I*.2);
            auto F=Checked(A->EvaluateTrackFrame(S,ETrackSide::After,EOutOfRangePolicy::Reject,&C));
            Require(std::abs(Checked(A->DistanceToStation(F.Distance))-S)<1e-9);
            Sum+=F.Origin.X+F.Basis.T.Y;
        }
        return Sum;
    };
    double Expected=Read();
    auto Check=[&]{Require(Read()==Expected);};
    std::thread T(Check);
    Check();
    T.join();
    std::puts("Stability passed");
}
