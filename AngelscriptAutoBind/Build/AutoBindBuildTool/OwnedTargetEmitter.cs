// SPDX-License-Identifier: MPL-2.0
using System.Text;

// The same emitter handles every method in a family. Parameters are declared
// data; reference direction drives SDK arguments and transactional outputs.
internal static class OwnedTargetEmitter
{
    internal record Parameter(string Type, string Name, string ScriptDeclaration, bool Output);
    internal record Target(string Method, string Stem, Parameter[] Parameters, string Provenance,
        string Fingerprint, string CounterPrefix, string ReturnType = "void",
        string ReturnDeclaration = "void", string ReturnKind = "None", bool Const = false,
        string Module = "EnhancedInput", string Space = "EnhancedInput")
    {
        internal string Signature => ReturnDeclaration + "(" + string.Join(",", Parameters.Select(p => p.ScriptDeclaration)) + ")";
    }

    internal static Target[] PlayerInput => new[] {
        new Target("FlushPressedKeys", "Flush", Array.Empty<Parameter>(),
            "ASAB.P4a.Override.v1|source=generated-bridge|owner=UEnhancedPlayerInput",
            "ASAB.P4a.OverrideFingerprint.v1|EnhancedInput.UEnhancedPlayerInput.FlushPressedKeys", ""),
        new Target("ProcessInputStack", "InputStack", new[] {
            new Parameter("const TArray<UInputComponent*>&", "InputComponentStack", "const TArray<UInputComponent>&in", false),
            new Parameter("const float", "DeltaTime", "float", false),
            new Parameter("const bool", "bGamePaused", "bool", false)
        }, "ASAB.OwnedTarget.v1|owner=UEnhancedPlayerInput",
            "ASAB.OwnedTarget.v1|EnhancedInput.UEnhancedPlayerInput.ProcessInputStack", "none")
    };
    internal static Target[] UserSettings => new[] {
        new Target("ApplySettings", "Apply", Array.Empty<Parameter>(),
            "ASAB.P4a.Override.v1|source=generated-bridge|owner=UEnhancedInputUserSettings",
            "ASAB.P4a.OverrideFingerprint.v1|EnhancedInput.UEnhancedInputUserSettings.ApplySettings", "UserSettings"),
        new Target("SaveSettings", "Save", Array.Empty<Parameter>(),
            "ASAB.OwnedTarget.v1|owner=UEnhancedInputUserSettings",
            "ASAB.OwnedTarget.v1|EnhancedInput.UEnhancedInputUserSettings.SaveSettings", "none"),
        new Target("ResetAllPlayerKeysInRow", "ResetRow", new[] {
            new Parameter("const FMapPlayerKeyArgs&", "InArgs", "const FMapPlayerKeyArgs&in", false),
            new Parameter("FGameplayTagContainer&", "FailureReason", "FGameplayTagContainer&out", true)
        }, "ASAB.OwnedTarget.v1|owner=UEnhancedInputUserSettings",
            "ASAB.OwnedTarget.v1|EnhancedInput.UEnhancedInputUserSettings.ResetAllPlayerKeysInRow", "none")
    };

    // Ability queries are explicitly registered. Defaults must never synthesize an
    // effect context through Super while owner/actor-info teardown is in progress.
    internal static Target[] GameplayAbility => new[] {
        Ability("CanBeCanceled", "Cancel", "bool", "bool", "Bool"),
        Ability("GetCostGameplayEffect", "Cost", "UGameplayEffect*", "UGameplayEffect", "Object"),
        Ability("GetContextFromOwner", "Context", "FGameplayEffectContextHandle", "FGameplayEffectContextHandle", "Value",
            new Parameter("FGameplayAbilityTargetDataHandle", "OptionalTargetData", "const FGameplayAbilityTargetDataHandle&in", false))
    };
    static Target Ability(string method, string stem, string nativeReturn, string scriptReturn, string kind, params Parameter[] parameters)
        => new(method, stem, parameters, "ASAB.OwnedTarget.v2|owner=UGameplayAbility",
            "ASAB.OwnedTarget.v2|GameplayAbilities.UGameplayAbility." + method, "none",
            nativeReturn, scriptReturn, kind, true, "GameplayAbilityTargetData", "GameplayAbility");
    internal static Target[] AnimInstance => new[] {
        new Target("NativeUpdateAnimation", "ScalarUpdate", new[] {
            new Parameter("float", "DeltaSeconds", "float", false)
        }, "ASAB.OwnedTarget.v3|owner=UAnimInstance",
            "ASAB.OwnedTarget.v3|Engine.UAnimInstance.NativeUpdateAnimation", "ScalarUpdate",
            Module: "Engine", Space: "AnimInstance"),
        new Target("NativeFinalizeAnimation", "ScalarFinalize", new[] {
            new Parameter("bool", "bWasEvaluated", "bool", false)
        }, "ASAB.OwnedTarget.v3|owner=UAnimInstance",
            "ASAB.OwnedTarget.v3|Engine.UAnimInstance.NativeFinalizeAnimation", "ScalarFinalize",
            Module: "Engine", Space: "AnimInstance"),
        new Target("GetLODLevel", "LOD", Array.Empty<Parameter>(), "ASAB.OwnedTarget.v2|owner=UAnimInstance",
            "ASAB.OwnedTarget.v2|Engine.UAnimInstance.GetLODLevel", "none", "int32", "int32", "Int32", true, "Engine", "AnimInstance"),
        new Target("TryGetPawnOwner", "Pawn", Array.Empty<Parameter>(), "ASAB.OwnedTarget.v2|owner=UAnimInstance",
            "ASAB.OwnedTarget.v2|Engine.UAnimInstance.TryGetPawnOwner", "none", "APawn*", "APawn", "Object", true, "Engine", "AnimInstance"),
        new Target("HandleNotify", "Notify", new[] {
            new Parameter("const FAnimNotifyEvent&", "AnimNotifyEvent", "const FAnimNotifyEvent&in", false)
        }, "ASAB.OwnedTarget.v2|owner=UAnimInstance",
            "ASAB.OwnedTarget.v2|Engine.UAnimInstance.HandleNotify", "none", "bool", "bool", "Bool", false, "Engine", "AnimInstance")
    };
    static string Qualifier(Target t) => t.Const ? " const" : "";
    static string ArgumentAddress(Parameter p) => p.Output
        ? "&Pending" + p.Name
        : $"const_cast<{p.Type.Replace("const ", "", StringComparison.Ordinal).TrimEnd('&')}*>(&{p.Name})";

    static string Parameters(Target t) => string.Join(", ", t.Parameters.Select(p => p.Type + " " + p.Name));
    static string Arguments(Target t) => string.Join(", ", t.Parameters.Select(p => p.Name));
    static string StableId(string native, Target t) => "AngelscriptAutoBind.Generated." + t.Space + "." + native + "." + t.Method;
    static bool Counters(Target t) => t.CounterPrefix != "none";
    static string Counter(Target t, string name) => t.CounterPrefix + name;

    internal static string Declarations(Target[] targets)
    {
        var b = new StringBuilder("\tvirtual void BeginDestroy() override;\n");
        foreach (var t in targets)
        {
            b.AppendLine($"\tvirtual {t.ReturnType} {t.Method}({Parameters(t)}){Qualifier(t)} override;");
            foreach (var method in new[] { $"{t.ReturnType} {t.Method}_Bridge({Parameters(t)}){Qualifier(t)}", $"{t.ReturnType} {t.Method}_Super({Parameters(t)}){Qualifier(t)}",
                $"bool RegisterGenerated{t.Stem}Callbacks()", $"bool StopGenerated{t.Stem}Callbacks()", $"bool AreGenerated{t.Stem}CallbacksDrained() const" })
            {
                b.AppendLine("\tUFUNCTION(BlueprintCallable, Category = \"Angelscript AutoBind\")");
                b.AppendLine("\t" + method + ";");
            }
        }
        return b.ToString();
    }
    internal static string Members(Target[] targets) => string.Join("\n", targets.Select(t =>
        $"\tAngelscriptAutoBind::FAutoBindTargetRegistration {t.Stem}Registration;\n\tbool b{t.Stem}AdmissionStopped = false;"));

    internal static string Definitions(string bridge, string native, string submission, Target[] targets)
    {
        if (targets.Select(t => t.Method).Distinct().Count() != targets.Length) throw new InvalidOperationException("Duplicate emitted target");
        foreach (var t in targets)
        foreach (var p in t.Parameters)
        {
            var isReferenceInput = p.Type.StartsWith("const ", StringComparison.Ordinal) && p.Type.EndsWith('&')
                && p.ScriptDeclaration.StartsWith("const ", StringComparison.Ordinal) && p.ScriptDeclaration.EndsWith("&in", StringComparison.Ordinal);
            // These are the by-value ABIs supported by Foundation invocation.
            // Top-level const does not change the native copy's call-scoped address.
            var valueType = p.Type.StartsWith("const ", StringComparison.Ordinal) ? p.Type[6..] : p.Type;
            var isScalarValueInput = !p.Output && (valueType == "float" || valueType == "bool")
                && p.ScriptDeclaration == valueType;
            if (p.Output ? !p.Type.EndsWith('&') || !p.ScriptDeclaration.EndsWith("&out", StringComparison.Ordinal)
                : !isReferenceInput && !isScalarValueInput && t.ReturnKind != "Value")
                throw new InvalidOperationException("Unsupported target parameter direction");
        }
        var b = new StringBuilder("namespace\n{\n");
        foreach (var t in targets)
        {
            b.AppendLine($"\tconst TCHAR* {t.Method}OverrideStableId = TEXT(\"{StableId(native, t)}\");");
            b.AppendLine($"\tAngelscriptAutoBind::FAutoBindTargetRegistry& {t.Stem}Registrations() {{ static AngelscriptAutoBind::FAutoBindTargetRegistry Table; return Table; }}");
            b.AppendLine($"\tbool Submit{t.Method}Descriptor(FString& OutReason)\n\t{{");
            b.AppendLine("\t\tAngelscriptAutoBind::FGeneratedVirtualOverrideDescriptor Descriptor;");
            b.AppendLine($"\t\tDescriptor.StableId = {t.Method}OverrideStableId;");
            b.AppendLine($"\t\tDescriptor.NativeClassPath = {native}::StaticClass()->GetPathName();");
            b.AppendLine($"\t\tDescriptor.BridgeClassPath = {bridge}::StaticClass()->GetPathName();");
            b.AppendLine($"\t\tDescriptor.ScriptModule = TEXT(\"{t.Module}\");");
            b.AppendLine($"\t\tDescriptor.ScriptMethodName = TEXT(\"{t.Method}_Native\");");
            b.AppendLine($"\t\tDescriptor.CanonicalSignature = TEXT(\"{t.Signature}\");");
            b.AppendLine($"\t\tDescriptor.ReturnDeclaration = TEXT(\"{t.ReturnDeclaration}\");");
            b.AppendLine($"\t\tDescriptor.ReturnKind = AngelscriptAutoBind::Foundation::EScriptReturnKind::{t.ReturnKind};");
            foreach (var p in t.Parameters) b.AppendLine($"\t\tDescriptor.ParameterDeclarations.Add(TEXT(\"{p.ScriptDeclaration}\"));");
            b.AppendLine($"\t\tDescriptor.Provenance = TEXT(\"{t.Provenance}\");\n\t\tDescriptor.Fingerprint = TEXT(\"{t.Fingerprint}\");");
            b.AppendLine("\t\treturn AngelscriptAutoBind::SubmitGeneratedVirtualOverrideDescriptor(Descriptor, OutReason);\n\t}");
        }
        b.AppendLine($"}}\nnamespace AngelscriptAutoBind::Generated::{targets[0].Space}\n{{");
        b.AppendLine($"\tbool {submission}(FString& OutReason)\n\t{{\n\t\treturn " + string.Join(" && ", targets.Select(t => $"Submit{t.Method}Descriptor(OutReason)")) + ";\n\t}\n}");
        b.AppendLine($"void {bridge}::BeginDestroy()\n{{");
        foreach (var t in targets) b.AppendLine($"\tStopGenerated{t.Stem}Callbacks();");
        b.AppendLine("\tSuper::BeginDestroy();\n}");
        foreach (var t in targets)
        {
            var stem = t.Stem;
            b.AppendLine($"bool {bridge}::RegisterGenerated{stem}Callbacks()\n{{");
            b.AppendLine("\tauto& Registry = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get();\n\tconst uint64 Epoch = Registry.GetActiveEpoch();");
            b.AppendLine($"\tif (!Registry.IsGeneratedVirtualOverrideInvocationAllowed({t.Method}OverrideStableId, this)) return false;");
            b.AppendLine($"\tif ({stem}Registration.IsAccepting(Epoch)) return true;\n\tif (!{stem}Registration.IsDrained() && !{stem}Registration.Stop()) return false;");
            b.AppendLine($"\t{stem}Registration = {stem}Registrations().Register(this, Epoch);\n\tif (!{stem}Registration.IsAccepting(Epoch)) return false;\n\tb{stem}AdmissionStopped = false;\n\treturn true;\n}}");
            b.AppendLine($"bool {bridge}::StopGenerated{stem}Callbacks()\n{{\n\tif (!IsInGameThread()) return false;\n\tb{stem}AdmissionStopped = true;\n\treturn {stem}Registration.Stop();\n}}");
            b.AppendLine($"bool {bridge}::AreGenerated{stem}CallbacksDrained() const\n{{\n\treturn {stem}Registration.IsDrained();\n}}");
            if (t.ReturnKind != "None")
            {
                EmitReturn(b, bridge, native, t);
                continue;
            }
            b.AppendLine($"void {bridge}::{t.Method}_Bridge({Parameters(t)})\n{{\n\t{t.Method}({Arguments(t)});\n}}");
            b.AppendLine($"void {bridge}::{t.Method}({Parameters(t)})\n{{");
            b.AppendLine("\tif (!IsInGameThread()) return;\n\tauto& Registry = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get();\n\tif (!Registry.IsObjectInvocationAllowed(this)) return;");
            b.AppendLine($"\tif (b{stem}AdmissionStopped) return;\n\tconst uint64 Epoch = Registry.GetActiveEpoch();\n\tRegisterGenerated{stem}Callbacks();\n\tAngelscriptAutoBind::FAutoBindTargetCall Call({stem}Registration, Epoch);\n\tif ({stem}Registration.IsAccepting(Epoch) && !Call.IsEntered()) return;");
            if (Counters(t)) b.AppendLine($"#if WITH_DEV_AUTOMATION_TESTS\n\t++{Counter(t, "BridgeEntryCount")};\n#endif");
            foreach (var p in t.Parameters.Where(p => p.Output)) b.AppendLine($"\t{p.Type.TrimEnd('&')} Pending{p.Name} = {p.Name};");
            b.AppendLine("\tTArray<AngelscriptAutoBind::Foundation::FScriptReferenceArgument> Arguments;");
            foreach (var p in t.Parameters)
            {
                var address = ArgumentAddress(p);
                b.AppendLine($"\tArguments.Add({{TEXT(\"{p.ScriptDeclaration}\"), {address}}});");
            }
            b.AppendLine($"\tswitch (Registry.InvokeGeneratedVirtualOverride({t.Method}OverrideStableId, this, Arguments))\n\t{{\n\tcase AngelscriptAutoBind::EAutoBindOverrideInvocationResult::Executed:");
            foreach (var p in t.Parameters.Where(p => p.Output)) b.AppendLine($"\t\t{p.Name} = MoveTemp(Pending{p.Name});");
            b.AppendLine("\t\treturn;\n\tcase AngelscriptAutoBind::EAutoBindOverrideInvocationResult::Failed:\n\tcase AngelscriptAutoBind::EAutoBindOverrideInvocationResult::LifecycleRejected:\n\t\treturn;\n\tcase AngelscriptAutoBind::EAutoBindOverrideInvocationResult::NotExecuted:\n\t\tbreak;\n\tdefault:\n\t\treturn;\n\t}");
            if (Counters(t)) b.AppendLine($"#if WITH_DEV_AUTOMATION_TESTS\n\t++{Counter(t, "NativeFallbackCount")};\n#endif");
            b.AppendLine($"\t{t.Method}_Super({Arguments(t)});\n}}");
            b.AppendLine($"void {bridge}::{t.Method}_Super({Parameters(t)})\n{{\n\tif (!AngelscriptAutoBind::FAutoBindOverrideRegistry::Get().IsObjectInvocationAllowed(this)) return;");
            if (Counters(t)) b.AppendLine($"#if WITH_DEV_AUTOMATION_TESTS\n\t++{Counter(t, "QualifiedSuperEntryCount")};\n#endif");
            b.AppendLine($"\t{native}::{t.Method}({Arguments(t)});\n}}");
        }
        return b.ToString();
    }
    static void EmitReturn(StringBuilder b, string bridge, string native, Target t)
    {
        var mutable = $"const_cast<{bridge}*>(this)";
        var fallback = t.ReturnKind == "Object" ? "nullptr" : t.ReturnType + "{}";
        b.AppendLine($"{t.ReturnType} {bridge}::{t.Method}_Bridge({Parameters(t)}){Qualifier(t)}\n{{\n\treturn {t.Method}({Arguments(t)});\n}}");
        b.AppendLine($"{t.ReturnType} {bridge}::{t.Method}({Parameters(t)}){Qualifier(t)}\n{{");
        b.AppendLine($"\tauto Default = [](const TCHAR* Reason) {{ UE_LOG(LogTemp, Display, TEXT(\"AutoBind return-default target={t.Method} reason=%s\"), Reason); return {fallback}; }};");
        b.AppendLine("\tif (!IsInGameThread()) return Default(TEXT(\"thread\"));\n\tauto& Registry = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get();");
        b.AppendLine("\tif (!Registry.IsObjectInvocationAllowed(this)) return Default(TEXT(\"lifecycle\"));");
        b.AppendLine($"\tif (b{t.Stem}AdmissionStopped) return Default(TEXT(\"stopped-or-draining\"));");
        b.AppendLine($"\tconst uint64 Epoch = Registry.GetActiveEpoch();\n\tif (!{t.Stem}Registration.IsAccepting(Epoch)) return Default(TEXT(\"unregistered-or-stale\"));");
        b.AppendLine($"\tAngelscriptAutoBind::FAutoBindTargetCall Call({mutable}->{t.Stem}Registration, Epoch);\n\tif (!Call.IsEntered()) return Default(TEXT(\"recursive-or-draining\"));");
        b.AppendLine("\tTArray<AngelscriptAutoBind::Foundation::FScriptReferenceArgument> Arguments;");
        foreach (var p in t.Parameters) b.AppendLine($"\tArguments.Add({{TEXT(\"{p.ScriptDeclaration}\"), {ArgumentAddress(p)}}});");
        b.AppendLine($"\t{t.ReturnType} Result = {fallback};\n\tAngelscriptAutoBind::Foundation::FScriptReturnStorage Return;");
        b.AppendLine($"\tReturn.Declaration = TEXT(\"{t.ReturnDeclaration}\");\n\tReturn.Kind = AngelscriptAutoBind::Foundation::EScriptReturnKind::{t.ReturnKind};\n\tReturn.Destination = &Result;\n\tReturn.Size = sizeof(Result);");
        var copy = t.ReturnKind == "Object" ? $"static_cast<{t.ReturnType}>(const_cast<void*>(Source))" : $"*static_cast<const {t.ReturnType}*>(Source)";
        b.AppendLine($"\tReturn.Copy = [](void* Destination, const void* Source) {{ *static_cast<{t.ReturnType}*>(Destination) = {copy}; }};");
        b.AppendLine($"\tconst auto Status = Registry.InvokeGeneratedVirtualOverride({t.Method}OverrideStableId, {mutable}, Arguments, Return);");
        b.AppendLine("\tif (Status != AngelscriptAutoBind::EAutoBindOverrideInvocationResult::Executed) return Default(Status == AngelscriptAutoBind::EAutoBindOverrideInvocationResult::Failed ? TEXT(\"script-failed\") : TEXT(\"not-executed-or-lifecycle\"));");
        if (t.ReturnKind == "Object") b.AppendLine($"\tif (Result && !IsValid(Result)) return Default(TEXT(\"invalid-object-return\"));");
        b.AppendLine("\treturn Result;\n}");
        b.AppendLine($"{t.ReturnType} {bridge}::{t.Method}_Super({Parameters(t)}){Qualifier(t)}\n{{\n\tif (!AngelscriptAutoBind::FAutoBindOverrideRegistry::Get().IsObjectInvocationAllowed(this)) return {fallback};\n\treturn {native}::{t.Method}({Arguments(t)});\n}}");
    }

}
