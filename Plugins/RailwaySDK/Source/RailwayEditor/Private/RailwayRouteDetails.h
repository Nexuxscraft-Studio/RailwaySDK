#pragma once

#include "IDetailCustomization.h"

/** Adds the commands for the level of a route to its values, in the asset editor and in Route Properties. */
class FRailwayRouteDetails final : public IDetailCustomization
{
public:
	virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override;
};
