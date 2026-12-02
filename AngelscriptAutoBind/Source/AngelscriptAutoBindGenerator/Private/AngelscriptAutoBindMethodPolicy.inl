// Copyright Cuviss Studio. All Rights Reserved.
// Shared VM arbitration; the static emitter embeds these same function bodies.
#ifndef AUTOBIND_METHOD_PARAMETERS
#define AUTOBIND_METHOD_PARAMETERS std::initializer_list<const char*>
#endif
// BEGIN METHOD_OWNER_IDENTITY_SOURCE
static bool AutoBindHasMethodIdentity(asIScriptEngine* Engine, asITypeInfo* Type, const char* Name,
        const char* ReturnType, AUTOBIND_METHOD_PARAMETERS Parameters, bool bReadOnly,
        const asITypeInfo* RequiredOwner = nullptr,
        bool (*IsProductOwner)(const asITypeInfo*) = nullptr) {
    static_cast<void>(ReturnType);
    for (asITypeInfo* CurrentType = Type; CurrentType; CurrentType = CurrentType->GetBaseType()) {
        for (asUINT Index = 0; Index < CurrentType->GetMethodCount(); ++Index) {
            auto* Function = CurrentType->GetMethodByIndex(Index);
            if (!Function || FCStringAnsi::Strcmp(Function->GetName(), Name) != 0
                || Function->IsReadOnly() != bReadOnly
                || (RequiredOwner && Function->GetObjectType() != RequiredOwner
                    && (!IsProductOwner || !IsProductOwner(Function->GetObjectType())))
                || Function->GetParamCount() != Parameters.size()) continue;
            bool bMatches = true;
            asUINT ParameterIndex = 0;
            for (const char* ParameterType : Parameters) {
                const int ExpectedParameterTypeId = Engine->GetTypeIdByDecl(ParameterType);
                int ActualParameterTypeId = -1;
                bMatches &= ExpectedParameterTypeId >= 0
                    && Function->GetParam(ParameterIndex++, &ActualParameterTypeId) >= 0
                    && ActualParameterTypeId == ExpectedParameterTypeId;
            }
            if (bMatches) return true;
        }
    }
    return false;
}
// END METHOD_OWNER_IDENTITY_SOURCE
// BEGIN NATIVE_DESCENDANT_METHOD_SOURCE
static bool AutoBindHasNativeDescendantMethod(asIScriptEngine* Engine, const UClass* NativeOwner,
        asITypeInfo* CallableOwner,
        const char* Name, const char* ReturnType, AUTOBIND_METHOD_PARAMETERS Parameters, bool bReadOnly,
        bool bAnyDeclaringOwner = false) {
    for (asUINT Index = 0; Index < Engine->GetObjectTypeCount(); ++Index) {
        auto* Type = Engine->GetObjectTypeByIndex(Index);
        if (!Type || (Type->GetFlags() & asOBJ_SCRIPT_OBJECT) != 0) continue;
        const UClass* NativeClass = FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId()).GetClass();
        if (!NativeClass || NativeClass == NativeOwner || !NativeClass->IsChildOf(NativeOwner)) continue;
        if (AutoBindHasMethodIdentity(Engine, Type, Name, ReturnType, Parameters, bReadOnly,
                bAnyDeclaringOwner ? nullptr : CallableOwner, AutoBindIsProductAliasOwner)) return true;
    }
    return false;
}
// END NATIVE_DESCENDANT_METHOD_SOURCE
// BEGIN NATIVE_INHERITED_METHOD_SOURCE
static bool AutoBindHasNativeInheritedMethod(asIScriptEngine* Engine, const UStruct* NativeOwner,
        const char* Name, const char* ReturnType, AUTOBIND_METHOD_PARAMETERS Parameters, bool bReadOnly) {
    for (const UStruct* Super = NativeOwner ? NativeOwner->GetSuperStruct() : nullptr;
         Super; Super = Super->GetSuperStruct()) {
        const FString SuperName = Super->GetName();
        const TCHAR* Prefixes[] = {TEXT("U"), TEXT("A"), TEXT("F"), TEXT("I")};
        for (const TCHAR* Prefix : Prefixes) {
            const FString ScriptName = FString(Prefix) + SuperName;
            auto* SuperType = Engine->GetTypeInfoByDecl(TCHAR_TO_UTF8(*ScriptName));
            if (SuperType && AutoBindHasMethodIdentity(Engine, SuperType, Name, ReturnType, Parameters, bReadOnly)) return true;
        }
        auto* SuperType = Engine->GetTypeInfoByDecl(TCHAR_TO_UTF8(*SuperName));
        if (SuperType && AutoBindHasMethodIdentity(Engine, SuperType, Name, ReturnType, Parameters, bReadOnly)) return true;
    }
    return false;
}
// END NATIVE_INHERITED_METHOD_SOURCE
#undef AUTOBIND_METHOD_PARAMETERS
