// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "Modules/ModuleManager.h"
IMPLEMENT_MODULE(FDefaultModuleImpl, AngelscriptGameplayGraphBindings)

#if WITH_DEV_AUTOMATION_TESTS
#include "AngelGraph.h"
#include "Misc/AutomationTest.h"
#include "AngelscriptManager.h"
#include "AngelscriptInclude.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoloASGameplayGraphTest,
    "SoloAS.Packs.GameplayGraph.NativeAndScriptTypes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSoloASGameplayGraphTest::RunTest(const FString& Parameters)
{
    UAngelGraph* Graph = NewObject<UAngelGraph>();
    const FGraphVertexHandle Vertex = Graph->CreateVertex();
    TestTrue(TEXT("restored graph creates a valid vertex"), Vertex.IsValid());
    TestEqual(TEXT("graph owns the vertex"), Graph->NumVertices(), 1);
    Graph->RemoveVertex(Vertex);
    TestEqual(TEXT("graph removes the vertex"), Graph->NumVertices(), 0);
    asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
    if (!TestNotNull(TEXT("script engine"), Engine)) return false;
    for (const char* Name : {"UGraph", "UGraphVertex", "UGraphIsland", "FGraphUniqueIndex", "FGraphHandle", "FGraphVertexHandle", "FGraphIslandHandle", "FEdgeSpecifier"})
        TestNotNull(UTF8_TO_TCHAR(Name), Engine->GetTypeInfoByName(Name));
    return true;
}
#endif
