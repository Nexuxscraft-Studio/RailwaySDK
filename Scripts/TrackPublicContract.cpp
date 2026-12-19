#include "TrackCore/TrackAlignmentBuilder.h"

// Check completeness in isolation from the private test fixtures.
namespace Railway::Track
{
template <class T> concept CompleteRuntimeRecord = requires { sizeof(T); };
struct FClothoidKnot;
static_assert(!CompleteRuntimeRecord<FClothoidKnot>);
static_assert(!CompleteRuntimeRecord<FHorizontalElement>);
static_assert(!CompleteRuntimeRecord<FProfileElement>);
static_assert(!CompleteRuntimeRecord<FCantInterval>);
}
