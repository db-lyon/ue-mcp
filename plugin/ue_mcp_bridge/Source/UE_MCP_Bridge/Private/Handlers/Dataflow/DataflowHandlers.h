#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonValue.h"
#include "Dom/JsonObject.h"

// #2234: the native Dataflow actions. Graph authoring is served by Unreal's own
// Dataflow toolsets (src/tools/epic/dataflow.generated.ts); what they leave out
// is running a graph's terminal nodes so the asset it builds (a fractured
// Geometry Collection, a cloth asset) is actually written. DataflowEngine is
// not a dependency of this module, so the engine's Dataflow library is reached
// through reflection and an engine without it gets a plain refusal.
class FDataflowHandlers
{
public:
	static void RegisterHandlers(class FMCPHandlerRegistry& Registry);

private:
	static TSharedPtr<FJsonValue> EvaluateTerminal(const TSharedPtr<FJsonObject>& Params);
};
