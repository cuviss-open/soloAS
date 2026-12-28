#include "PrecompiledData.h"


#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
                                                                                                                   
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
                                                                                                                 
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
                                                                                                       
#include "AngelscriptCoreExtensionPoints.h"
#include "AngelscriptExecutionQuiescence.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Hash/Blake3.h"
#include "AngelscriptStructLiveValues.h"
#include "Misc/EngineVersion.h"
#include "Misc/Paths.h"
                                                                                                     

#include "AngelscriptManager.h"
#include "StaticJIT/StaticJITConfig.h"
#include "StaticJIT/StaticJITHeader.h"

#include "StartAngelscriptHeaders.h"
#include "as_scriptfunction.h"
#include "as_objecttype.h"
#include "as_module.h"
#include "as_scriptengine.h"
#include "as_callfunc.h"
                                                                                                       
#include "as_bytecode.h"
                                                                                                     
#include "EndAngelscriptHeaders.h"



double TIMER_ProcessBytecode = 0.0;
double TIMER_CreateFunction = 0.0;
double   TIMER_LoadBytecode = 0.0;
double   TIMER_CreateParameters = 0.0;
double TIMER_CreateFunctionSignature = 0.0;
double TIMER_CreateClass = 0.0;
double TIMER_ProcessProperties = 0.0;
double TIMER_CreateFunctions = 0.0;
double TIMER_PreProcessFunctions = 0.0;
double   TIMER_AppendProperties = 0.0;
double   TIMER_VirtualTableLookup = 0.0;
double   TIMER_AppendShadowMethods = 0.0;
double TIMER_ProcessFunctions = 0.0;
double TIMER_TypeInfoLookup = 0.0;
double   TIMER_GetNamespace = 0.0;
double   TIMER_FindModuleForType = 0.0;
double   TIMER_FindTypeInModule = 0.0;
double   TIMER_FindTypeInEngine = 0.0;
double   TIMER_FindHardcodedType = 0.0;
double   TIMER_FindTemplateInstance = 0.0;
double   TIMER_FindTemplateSubType = 0.0;
double   TIMER_UpdateReferenceMap = 0.0;
double   TIMER_TypeReferenceFind = 0.0;
double TIMER_FunctionLookup = 0.0;
double TIMER_GlobalLookup = 0.0;
double TIMER_PropertyLookup = 0.0;
double TIMER_GetModulesToCompile = 0.0;

FMemStackBase GScriptPreallocatedMemStack;
TChunkedArray<TTypeCompatibleBytes<asCObjectType>> ObjectTypeArena;
TChunkedArray<TTypeCompatibleBytes<asCEnumType>> EnumTypeArena;
TChunkedArray<TTypeCompatibleBytes<asCScriptFunction>> ScriptFunctionArena;
TChunkedArray<TTypeCompatibleBytes<asCGlobalProperty>> GlobalPropertyArena;
TChunkedArray<TTypeCompatibleBytes<asCObjectProperty>> ObjectPropertyArena;
                                                                                                       
thread_local FMemStackBase* GScopedScriptPreallocatedMemStack = nullptr;

TUniquePtr<FPreparedModuleCacheSet> FPreparedModuleCacheSet::Decode(asIScriptEngine* Engine,
	TConstArrayView<uint8> Bytes, const FGuid& ExpectedGuid, FString& Error)
{
	Error.Reset();
	if (!IsInGameThread() || Bytes.IsEmpty() || !ExpectedGuid.IsValid())
	{
		Error = TEXT("Module cache preparation requires GT, nonempty bytes and an exact DataGuid");
		return nullptr;
	}
	auto Prepared = MakeUnique<FPreparedModuleCacheSet>();
	FScopedPrecompiledMemStack AllocationScope(Prepared->Arena);
	Prepared->Reader = MakeUnique<FAngelscriptPrecompiledData>(Engine);
	auto& Data = *Prepared->Reader;
	Data.LoadedData.Append(Bytes.GetData(), Bytes.Num());
	FMemoryReaderWithPtr Archive(Data.LoadedData);
	Archive.SetIsPersistent(true);
	Archive.SetWantBinaryPropertySerialization(true);
	Archive << Data;
	if (Archive.IsError() || Archive.Tell() != Archive.TotalSize() ||
		!Data.IsValidForCurrentBuild() || Data.DataGuid != ExpectedGuid)
	{
		Error = TEXT("Module cache bytes, build or DataGuid do not match the verified input");
		return nullptr;
	}
	if (!ValidateStructure(Data, Error)) return nullptr;
	return Prepared;
}

bool FPreparedModuleCacheSet::ValidateStructure(const FAngelscriptPrecompiledData& Data, FString& Error)
{
	Error.Reset();
	auto Fail = [&]() { Error = TEXT("Module cache declaration arrays or bytecode reference tables are incomplete"); return false; };
	auto Type = [&](const FAngelscriptPrecompiledReference& Ref)
	{ return Ref.OldReference == 0 || Data.TypeReferences.Contains(Ref.OldReference); };
	auto Usage = [&](const FAngelscriptPrecompiledDataType& Value) { return Type(Value.TypeInfo); };
	auto TypeId = [&](int32 Id)
	{
		if (Id >= 0 && Id <= asTYPEID_LAST_PRIMITIVE) return true;
		const auto* Pointer = Data.TypeIdReferenceToPointer.Find(Id & (asTYPEID_MASK_SEQNBR | asTYPEID_MASK_OBJECT));
		return Pointer && Data.TypeReferences.Contains(*Pointer);
	};
	auto FunctionId = [&](int32 Id)
	{
		const auto* Pointer = Data.FunctionIdReferenceToPointer.Find(Id);
		return Pointer && Data.FunctionReferences.Contains(*Pointer);
	};
	for (const auto& Entry : Data.TypeIdReferenceToPointer)
		if (!Data.TypeReferences.Contains(Entry.Value)) return Fail();
	for (const auto& Entry : Data.FunctionIdReferenceToPointer)
		if (!Data.FunctionReferences.Contains(Entry.Value)) return Fail();
	for (const auto& Entry : Data.TypeReferences)
		for (const auto& SubType : Entry.Value.SubTypes)
			if (!Usage(SubType)) return Fail();
	for (const auto& Entry : Data.FunctionReferences)
	{
		if (!Type(Entry.Value.ObjectType) || !Usage(Entry.Value.ReturnType)
			|| (Entry.Value.bIsMethod && Entry.Value.ObjectType.OldReference == 0)) return Fail();
		for (const auto& Parameter : Entry.Value.ParameterTypes) if (!Usage(Parameter)) return Fail();
	}
	for (const auto& Entry : Data.PropertyReferences) if (!TypeId(Entry.Value.OldTypeId)) return Fail();
	auto Function = [&](const FAngelscriptPrecompiledFunction& Value)
	{
		const int32 Params = Value.ParameterTypes.Num();
		if (!Usage(Value.ReturnType) || Value.ParameterNames.Num() != Params || Value.ParameterFlags.Num() != Params
			|| Value.ParameterDefaultArgs.Num() != Params || Value.MetaSpec.Num() != Value.MetaValues.Num()
			|| Value.ObjVariableTypes.Num() != Value.ObjVariablePos.Num()
			|| Value.ObjVariablesOnHeap < 0 || Value.ObjVariablesOnHeap > Value.ObjVariableTypes.Num()
			|| Value.VariableInfoProgramPos.Num() != Value.VariableInfoOffset.Num()
			|| Value.VariableInfoOffset.Num() != Value.VariableInfoOption.Num()) return false;
		for (const auto& Parameter : Value.ParameterTypes) if (!Usage(Parameter)) return false;
		for (const auto& Variable : Value.ObjVariableTypes) if (!Type(Variable)) return false;
		for (int32 Offset = 0; Offset < Value.ByteCode.Num();)
		{
			const auto* Code = Value.ByteCode.GetData() + Offset;
			const auto Op = asEBCInstr(*reinterpret_cast<const asBYTE*>(Code));
            if (Op >= asBC_MAXBYTECODE) return false;
			const int32 Size = asBCTypeSize[asBCInfo[Op].type];
			if (Size <= 0 || Size > Value.ByteCode.Num() - Offset) return false;
			switch (Op)
			{
			case asBC_PshGPtr: case asBC_PshG4: case asBC_LdGRdR4: case asBC_CpyVtoG4:
			case asBC_CpyGtoV4: case asBC_LDG: case asBC_PGA: case asBC_SetG4:
				if (asBC_PTRARG(Code) && !Data.GlobalReferences.Contains(int64(asBC_PTRARG(Code)))) return false;
				break;
			case asBC_CALL: case asBC_CALLBND: case asBC_CALLINTF:
				if (!FunctionId(asBC_INTARG(Code))) return false;
				break;
			case asBC_CopyScript: case asBC_FinConstruct: case asBC_FREE: case asBC_DestructScript: case asBC_OBJTYPE:
				if (!Type({int64(asBC_PTRARG(Code))})) return false;
				break;
			case asBC_CALLSYS: case asBC_FuncPtr: case asBC_Thiscall1:
				if (asBC_PTRARG(Code) && !Data.FunctionReferences.Contains(int64(asBC_PTRARG(Code)))) return false;
				break;
			case asBC_ALLOC:
				if (!Type({int64(asBC_PTRARG(Code))}) || (asBC_INTARG(Code + AS_PTR_SIZE) && !FunctionId(asBC_INTARG(Code + AS_PTR_SIZE)))) return false;
				break;
			case asBC_COPY: case asBC_TYPEID: case asBC_Cast:
				if (!TypeId(asBC_INTARG(Code))) return false;
				break;
			case asBC_SetListType:
				if (!TypeId(asBC_INTARG(Code + 1))) return false;
				break;
			case asBC_STR: return false;
			default: break;
			}
			Offset += Size;
		}
		return true;
	};
	for (const auto& Entry : Data.Modules)
	{
		const auto& Module = Entry.Value;
		if (Entry.Key != Module.ModuleName.UnrealString()) return Fail();
		for (const auto& Value : Module.Functions) if (!Function(Value)) return Fail();
		for (const auto& Value : Module.GlobalVariables)
			if (!Usage(Value.Type) || (!Value.bIsDefaultInit && !Value.bIsPureConstant && Value.bHasInitFunction && !Function(Value.InitFunc))) return Fail();
		for (const auto& Value : Module.Enums) if (Value.EnumNames.Num() != Value.EnumValues.Num()) return Fail();
		for (const auto& Class : Module.Classes)
		{
			if (!Type(Class.DerivedFrom) || !Type(Class.ShadowType) || Class.MetaSpec.Num() != Class.MetaValues.Num()
				|| Class.BehaviorFunctions.Num() != Class.BehaviorFunctionTypes.Num()) return Fail();
			for (int32 Index : Class.MethodTable) if (Index != -1 && !Class.Methods.IsValidIndex(Index)) return Fail();
			for (const auto& Ref : Class.FactoryRefs) if (Ref.OldReference && !FunctionId(int32(Ref.OldReference))) return Fail();
			for (const auto& Ref : Class.BehaviorRefs) if (Ref.OldReference && !FunctionId(int32(Ref.OldReference))) return Fail();
			for (const auto& Property : Class.Properties)
				if (!Usage(Property.Type) || Property.MetaSpec.Num() != Property.MetaValues.Num()) return Fail();
			for (const auto& Value : Class.Methods) if (!Function(Value)) return Fail();
			for (const auto& Value : Class.Constructors) if (!Function(Value)) return Fail();
			for (const auto& Value : Class.BehaviorFunctions) if (!Function(Value)) return Fail();
		}
	}
	return true;
}

bool FPreparedModuleCacheSet::DecodeVerified(asIScriptEngine* Engine,
	const AngelscriptCoreExtensionPoints::FVerifiedCacheSetView& Set,
	TArray<TUniquePtr<FPreparedModuleCacheSet>>& OutMembers, FString& Error)
{
	Error.Reset();
	auto Fail = [&](const TCHAR* Reason) { Error = Reason; return false; };
	if (!IsInGameThread() || !IsAngelscriptExecutionWriterHeldByCurrentThread())
		return Fail(TEXT("Verified cache preparation requires the game-thread writer"));
	if (Set.Format != TEXT("soloas-module-cache-set-v1") || Set.Manifest.IsEmpty() || Set.Files.IsEmpty()
		|| !Set.DataGuid.IsValid())
		return Fail(TEXT("Verified cache format, manifest, members or set GUID is invalid"));
	for (uint8 Byte : Set.Manifest) if (Byte == 0) return Fail(TEXT("Verified cache manifest contains a NUL byte"));
	TArray<uint8> ManifestBytes;
	ManifestBytes.Append(Set.Manifest.GetData(), Set.Manifest.Num());
	FUTF8ToTCHAR Text(reinterpret_cast<const ANSICHAR*>(ManifestBytes.GetData()), ManifestBytes.Num());
	TSharedPtr<FJsonObject> Manifest;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString(Text.Length(), Text.Get())), Manifest) || !Manifest)
		return Fail(TEXT("Verified cache manifest is not a JSON object"));
	double Version = 0;
	FString Format, Build, Configuration, GuidText;
	FGuid SetGuid;
	const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
	if (!Manifest->TryGetNumberField(TEXT("schemaVersion"), Version) || Version != 1
		|| !Manifest->TryGetStringField(TEXT("format"), Format) || Format != Set.Format
		|| !Manifest->TryGetStringField(TEXT("buildIdentity"), Build) || Build != Set.BuildIdentity || Build != FEngineVersion::Current().ToString()
		|| !Manifest->TryGetStringField(TEXT("configurationIdentity"), Configuration) || Configuration != Set.ConfigurationIdentity
		|| !Manifest->TryGetStringField(TEXT("setGuid"), GuidText) || !FGuid::ParseExact(GuidText, EGuidFormats::Digits, SetGuid) || SetGuid != Set.DataGuid
		|| !Manifest->TryGetArrayField(TEXT("modules"), Entries) || !Entries || Entries->Num() != Set.Files.Num())
		return Fail(TEXT("Verified cache manifest identity or member count does not match the signed snapshot"));
    TSharedPtr<const TMap<FString, FCacheNativeLayout>> SignedLayouts;
    if (Manifest->HasField(TEXT("nativeTypeLayouts")))
    {
        const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
        if (!Manifest->TryGetArrayField(TEXT("nativeTypeLayouts"), Rows) || !Rows)
            return Fail(TEXT("nativeTypeLayouts must be a signed array"));
        auto Layouts = MakeShared<TMap<FString, FCacheNativeLayout>>();
        for (const auto& Value : *Rows)
        {
            if (!Value || Value->Type != EJson::Object) return Fail(TEXT("Native layout witness is not an object"));
            const auto& Row = Value->AsObject();
            FCacheNativeLayout Layout;
            double Size = 0, Alignment = 0;
            FString Flags;
            if (!Row->TryGetStringField(TEXT("declaration"), Layout.Declaration) || Layout.Declaration.IsEmpty()
                || Layouts->Contains(Layout.Declaration)
                || !Row->TryGetNumberField(TEXT("size"), Size) || Size < 0 || Size > MAX_int32 || Size != FMath::FloorToDouble(Size)
                || !Row->TryGetNumberField(TEXT("alignment"), Alignment) || Alignment < 1 || Alignment > MAX_int32 || Alignment != FMath::FloorToDouble(Alignment)
                || !Row->TryGetStringField(TEXT("flags"), Flags) || Flags.Len() != 18 || !Flags.StartsWith(TEXT("0x")))
                return Fail(TEXT("Native layout witness has an invalid or repeated declaration, size, alignment or flags"));
            for (int32 I = 2; I < Flags.Len(); ++I)
                if (!FChar::IsHexDigit(Flags[I])) return Fail(TEXT("Native layout flags are not exact hexadecimal"));
            Layout.Size = int32(Size);
            Layout.Alignment = int32(Alignment);
            if (!FMath::IsPowerOfTwo(Layout.Alignment)) return Fail(TEXT("Native layout alignment is not a power of two"));
            Layout.Flags = FCString::Strtoui64(*Flags + 2, nullptr, 16);
            const FString Key = Layout.Declaration;
            Layouts->Add(Key, MoveTemp(Layout));
        }
        SignedLayouts = Layouts;
    }
	struct FMember
	{
		FString Name, Path, Identity;
		FGuid Guid;
		TArray<FString> Dependencies;
	};
	TArray<FMember> Members;
	TSet<FString> Names, Paths;
	TSet<FGuid> Guids;
	for (const auto& Value : *Entries)
	{
		if (!Value || Value->Type != EJson::Object) return Fail(TEXT("Verified cache member is not an object"));
		const auto& Object = Value->AsObject();
		FMember Member;
		const TArray<TSharedPtr<FJsonValue>>* Dependencies = nullptr;
		if (!Object->TryGetStringField(TEXT("module"), Member.Name) || Member.Name.IsEmpty()
			|| !Object->TryGetStringField(TEXT("file"), Member.Path) || Member.Path.IsEmpty()
			|| Member.Path.Contains(TEXT("..")) || Member.Path.Contains(TEXT("\\")) || Member.Path.Contains(TEXT(":"))
			|| !FPaths::IsRelative(Member.Path) || !Member.Path.EndsWith(TEXT(".Cache"), ESearchCase::CaseSensitive)
			|| !Object->TryGetStringField(TEXT("dataGuid"), GuidText) || !FGuid::ParseExact(GuidText, EGuidFormats::Digits, Member.Guid) || !Member.Guid.IsValid()
			|| !Object->TryGetStringField(TEXT("contentIdentity"), Member.Identity) || Member.Identity.IsEmpty()
			|| !Object->TryGetArrayField(TEXT("dependencies"), Dependencies) || !Dependencies
			|| Names.Contains(Member.Name) || Paths.Contains(Member.Path) || Guids.Contains(Member.Guid))
			return Fail(TEXT("Verified cache member identity or path is invalid or repeated"));
		TSet<FString> SeenDependencies;
		for (const auto& Dependency : *Dependencies)
		{
			FString Name;
			if (!Dependency || !Dependency->TryGetString(Name) || Name.IsEmpty() || Name == Member.Name || SeenDependencies.Contains(Name))
				return Fail(TEXT("Verified cache dependencies are invalid or repeated"));
			SeenDependencies.Add(Name);
			Member.Dependencies.Add(MoveTemp(Name));
		}
		Names.Add(Member.Name); Paths.Add(Member.Path); Guids.Add(Member.Guid);
		Members.Add(MoveTemp(Member));
	}
	TMap<FString, const AngelscriptCoreExtensionPoints::FVerifiedCacheFileView*> Files;
	for (const auto& File : Set.Files)
	{
		FString Path(File.RelativePath);
		if (!Paths.Contains(Path) || Files.Contains(Path)) return Fail(TEXT("Verified cache snapshot has an extra or repeated file"));
		Files.Add(MoveTemp(Path), &File);
	}
	TArray<TUniquePtr<FPreparedModuleCacheSet>> Prepared;
	for (const auto& Member : Members)
	{
		const auto* const* File = Files.Find(Member.Path);
		if (!File || (*File)->Bytes.IsEmpty() || (*File)->ContentIdentity != Member.Identity)
			return Fail(TEXT("Verified cache snapshot is missing a signed member"));
		TArray<uint8> Bytes;
		Bytes.Append((*File)->Bytes.GetData(), (*File)->Bytes.Num());
		const FString Identity = TEXT("blake3:") + LexToString(FBlake3::HashBuffer(Bytes.GetData(), Bytes.Num()));
		if (Identity != Member.Identity) return Fail(TEXT("Verified cache member bytes do not match the signed content identity"));
		auto Data = Decode(Engine, Bytes, Member.Guid, Error);
		if (!Data) return false;
		if (Configuration != LexToString(Data->Reader->BuildIdentifier) || Data->Reader->Modules.Num() != 1
			|| !Data->Reader->Modules.Contains(Member.Name))
			return Fail(TEXT("Verified cache member does not contain its exact declared module and configuration"));
		for (const auto& Dependency : Member.Dependencies)
			if (!Names.Contains(Dependency) && (!Engine || !Engine->GetModule(TCHAR_TO_ANSI(*Dependency), asGM_ONLY_IF_EXISTS)))
				return Fail(TEXT("Verified cache set is missing a declared dependency"));
		Data->Reader->Modules.FindChecked(Member.Name).Dependencies = Member.Dependencies;
        Data->VerifiedRelativePath = Member.Path;
        Data->VerifiedContentIdentity = Member.Identity;
        Data->SignedNativeLayouts = SignedLayouts;
		Prepared.Add(MoveTemp(Data));
	}
	OutMembers = MoveTemp(Prepared);
	return true;
}

namespace
{
bool IsCacheNativeLayoutType(const asCTypeInfo* Type)
{
    return Type && !(Type->flags & (asOBJ_SCRIPT_OBJECT | asOBJ_TEMPLATE_SUBTYPE))
        && Type != &Type->engine->scriptTypeBehaviours && Type != &Type->engine->functionBehaviours;
}

FString CacheTypeDeclaration(const FAngelscriptPrecompiledData& Data, int64 Id, TSet<int64>& Visiting)
{
    const auto* Ref = Data.TypeReferences.Find(Id);
    if (!Ref || Visiting.Contains(Id)) return {};
    Visiting.Add(Id);
    ON_SCOPE_EXIT { Visiting.Remove(Id); };
    FString Key = Ref->SubTypes.Num() || Ref->Module.Len() == 0
        ? TEXT("native::") : TEXT("script(") + Ref->Module.UnrealString() + TEXT(")::");
    if (Ref->Namespace.Len()) Key += Ref->Namespace.UnrealString() + TEXT("::");
    Key += Ref->Name.UnrealString();
    if (Ref->SubTypes.Num())
    {
        Key += TEXT("<");
        for (int32 I = 0; I < Ref->SubTypes.Num(); ++I)
        {
            const auto& Sub = Ref->SubTypes[I];
            FString Name;
            if (Sub.TypeInfo.OldReference)
            {
                Name = CacheTypeDeclaration(Data, Sub.TypeInfo.OldReference, Visiting);
                if (Name.IsEmpty()) return {};
            }
            else
            {
                switch (eTokenType(Sub.TokenType))
                {
                case ttVoid: Name = TEXT("void"); break;
                case ttBool: Name = TEXT("bool"); break;
                case ttInt8: Name = TEXT("int8"); break;
                case ttInt16: Name = TEXT("int16"); break;
                case ttInt: Name = TEXT("int"); break;
                case ttInt64: Name = TEXT("int64"); break;
                case ttUInt8: Name = TEXT("uint8"); break;
                case ttUInt16: Name = TEXT("uint16"); break;
                case ttUInt: Name = TEXT("uint"); break;
                case ttUInt64: Name = TEXT("uint64"); break;
                case ttFloat: Name = TEXT("float"); break;
                case ttFloat32: Name = TEXT("float32"); break;
                case ttFloat64: Name = TEXT("float64"); break;
                case ttDouble: Name = TEXT("double"); break;
                case ttQuestion: Name = TEXT("?"); break;
                default: return {};
                }
            }
            if (Sub.bIsObjectConst) Name = TEXT("const ") + Name;
            if (Sub.bIsObjectHandle) Name += Sub.bIsConstHandle ? TEXT("@const") : TEXT("@");
            if (Sub.bIsReference) Name += TEXT("&");
            if (I) Key += TEXT(",");
            Key += Name;
        }
        Key += TEXT(">");
    }
    return Key;
}

bool ResolveProducerCacheType(FAngelscriptPrecompiledData& Data, int64 Id, TSet<int64>& Visiting, FString& Error)
{
    if (!Id || Data.CachedPointerReferences.Contains(Id)) return true;
    const auto* Ref = Data.TypeReferences.Find(Id);
    if (!Ref || Visiting.Contains(Id)) { Error = TEXT("Producer cache has a cyclic or missing type reference"); return false; }
    Visiting.Add(Id);
    ON_SCOPE_EXIT { Visiting.Remove(Id); };
    for (const auto& Sub : Ref->SubTypes)
        if (!ResolveProducerCacheType(Data, Sub.TypeInfo.OldReference, Visiting, Error)) return false;
    auto* Namespace = Data.Engine->FindNameSpace(*Ref->Namespace);
    asCTypeInfo* Type = nullptr;
    if (FCStringAnsi::Strcmp(*Ref->Module, "$__T__") == 0)
    {
        auto* Base = CastToObjectType(static_cast<asCTypeInfo*>(Data.Engine->GetTypeInfo(*Ref->Namespace, Data.Engine->defaultNamespace)));
        if (Base) for (asUINT I = 0; I < Base->templateSubTypes.GetLength(); ++I)
        {
            auto* Sub = Base->templateSubTypes[I].GetTypeInfo();
            if (Sub && Sub->name == *Ref->Name) { Type = Sub; break; }
        }
    }
    else if (Ref->Module.Len() && Ref->SubTypes.IsEmpty())
    {
        auto* Module = static_cast<asCModule*>(Data.Engine->GetModule(*Ref->Module, asGM_ONLY_IF_EXISTS));
        if (Module && Namespace) Type = Module->GetType(*Ref->Name, Namespace);
    }
    else if (Namespace) Type = static_cast<asCTypeInfo*>(Data.Engine->GetTypeInfo(*Ref->Name, Namespace));
    if (!Type && FCStringAnsi::Strcmp(*Ref->Name, "$obj") == 0) Type = &Data.Engine->scriptTypeBehaviours;
    if (!Type && FCStringAnsi::Strcmp(*Ref->Name, "$func") == 0) Type = &Data.Engine->functionBehaviours;
    if (Type && Ref->SubTypes.Num())
    {
        auto* Base = CastToObjectType(Type);
        Type = nullptr;
        asCArray<asCDataType> SubTypes;
        SubTypes.SetLength(Ref->SubTypes.Num());
        for (int32 I = 0; I < Ref->SubTypes.Num(); ++I) Ref->SubTypes[I].Create(Data, SubTypes[I]);
        // A producer query never invokes template callbacks or creates bindings.
        for (const auto& Bucket : Data.Engine->templateInstanceBuckets)
            for (auto* Candidate : Bucket.Value)
            {
                if (Candidate->templateBaseType != Base || Candidate->templateSubTypes.GetLength() != SubTypes.GetLength()) continue;
                bool bSame = true;
                for (asUINT I = 0; I < SubTypes.GetLength(); ++I) bSame &= Candidate->templateSubTypes[I] == SubTypes[I];
                if (bSame) { Type = Candidate; break; }
            }
    }
    if (!Type || reinterpret_cast<UPTRINT>(Type) != UPTRINT(Id))
    { Error = TEXT("Native layout sealing requires the original unmodified producer VM and exact cache type identities"); return false; }
    Data.CachedPointerReferences.Add(Id, Type);
    return true;
}

bool AddCacheNativeLayouts(FAngelscriptPrecompiledData& Data, TMap<FString, FCacheNativeLayout>& Layouts, FString& Error, bool bAllowIncomplete = false)
{
    for (const auto& Entry : Data.TypeReferences)
    {
        auto* const* Pointer = Data.CachedPointerReferences.Find(Entry.Key);
        auto* Type = Pointer ? static_cast<asCTypeInfo*>(*Pointer) : nullptr;
        if (!IsCacheNativeLayoutType(Type)) continue;
        TSet<int64> Visiting;
        const FString Key = CacheTypeDeclaration(Data, Entry.Key, Visiting);
        if (Key.IsEmpty() || (!bAllowIncomplete && Type->size < 0) || Type->alignment <= 0)
        { Error = TEXT("Native cache declaration or finalized layout is unavailable"); return false; }
        FCacheNativeLayout Layout {Key, Type->size, Type->alignment, uint64(Type->flags), Entry.Value.SubTypes.Num() != 0};
        if (const auto* Old = Layouts.Find(Key))
            if (Old->Size != Layout.Size || Old->Alignment != Layout.Alignment || Old->Flags != Layout.Flags)
            { Error = TEXT("Native cache declaration has conflicting layouts"); return false; }
        Layouts.Add(Key, MoveTemp(Layout));
    }
    return true;
}
}

bool FPreparedModuleCacheSet::Produce(asIScriptEngine* Engine,
    TConstArrayView<TSharedRef<FAngelscriptModuleDesc>> Modules,
    TSharedPtr<const AngelscriptCoreExtensionPoints::FProducedModuleCacheSet>& Output, FString& Error)
{
    using namespace AngelscriptCoreExtensionPoints;
    check(IsInGameThread() && IsAngelscriptExecutionWriterHeldByCurrentThread());
    TSet<FString> Names;
    for (const auto& Desc : Modules)
    {
        if (Desc->ModuleName.IsEmpty() || Names.Contains(Desc->ModuleName) || !Desc->ScriptModule
            || Desc->bCompileError || Desc->ScriptModule->discarded
            || Engine->GetModule(TCHAR_TO_UTF8(*Desc->ModuleName), asGM_ONLY_IF_EXISTS) != Desc->ScriptModule
            || Desc->ModuleName != UTF8_TO_TCHAR(Desc->ScriptModule->GetName()))
        { Error = TEXT("Cache producer requires unique exact live module descriptors in the supplied VM"); return false; }
        for (asUINT I = 0; I < Desc->ScriptModule->scriptFunctions.GetLength(); ++I)
        {
            auto* Function = Desc->ScriptModule->scriptFunctions[I];
            if (!Function || Function->funcType != asFUNC_SCRIPT) continue;
            const auto Count = Function->parameterTypes.GetLength();
            if (!Function->scriptData || !Function->CompileData
                || Function->CompileData->parameterNames.GetLength() < Count
                || Function->CompileData->defaultArgs.GetLength() < Count
                || Function->CompileData->inOutFlags.GetLength() < Count)
            { Error = TEXT("Cache producer requires retained bytecode and complete parameter metadata"); return false; }
        }
        Names.Add(Desc->ModuleName);
    }
    auto Produced = MakeShared<FProducedModuleCacheSet>();
    Produced->SetGuid = FGuid::NewGuid();
    Produced->BuildIdentity = FEngineVersion::Current().ToString();
    TArray<TSharedPtr<FJsonValue>> Entries;
    // Serialization shares the private arena; each file must finish before the
    // next serializer releases its allocation mark. The VM remains unchanged.
    for (const auto& Desc : Modules)
    {
        FAngelscriptPrecompiledData Data(Engine);
        Data.ModuleDesc = Desc;
        Data.BuildIdentifier = Data.GetCurrentBuildIdentifier();
        if (Data.BuildIdentifier == -1)
        { Error = TEXT("Cache producer build configuration is unsupported"); return false; }
        Produced->ConfigurationIdentity = LexToString(Data.BuildIdentifier);
        auto& Module = Data.Modules.Add(Desc->ModuleName);
        Module.InitFrom(Data, Desc->ScriptModule);
        for (const auto& Name : FAngelscriptManager::StaticNames) Data.StaticNames.Add(Name.ToString());
        if (!ValidateStructure(Data, Error)) return false;
        auto& File = Produced->Files.AddDefaulted_GetRef();
        File.ModuleName = Desc->ModuleName;
        File.RelativePath = FString::Printf(TEXT("modules/%d.Cache"), Produced->Files.Num() - 1);
        File.DataGuid = Data.DataGuid;
        File.Dependencies = Module.Dependencies;
        File.Dependencies.Sort();
        FMemoryWriter Archive(File.Bytes, true);
        Archive.SetWantBinaryPropertySerialization(true);
        Archive << Data;
        if (Archive.IsError()) { Error = TEXT("Module cache serialization failed"); return false; }
        File.ContentIdentity = TEXT("blake3:") + LexToString(FBlake3::HashBuffer(File.Bytes.GetData(), File.Bytes.Num()));
        auto Entry = MakeShared<FJsonObject>();
        Entry->SetStringField(TEXT("module"), File.ModuleName);
        Entry->SetStringField(TEXT("file"), File.RelativePath);
        Entry->SetStringField(TEXT("dataGuid"), File.DataGuid.ToString(EGuidFormats::Digits));
        Entry->SetStringField(TEXT("contentIdentity"), File.ContentIdentity);
        TArray<TSharedPtr<FJsonValue>> Dependencies;
        for (const auto& Dependency : File.Dependencies) Dependencies.Add(MakeShared<FJsonValueString>(Dependency));
        Entry->SetArrayField(TEXT("dependencies"), Dependencies);
        Entries.Add(MakeShared<FJsonValueObject>(Entry));
    }
    TArray<FVerifiedCacheFileView> Files;
    for (const auto& File : Produced->Files) Files.Add({File.RelativePath, File.ContentIdentity, File.Bytes});
    if (!SealNativeLayouts(Engine, Files, Produced->NativeTypeLayoutsJson, Error)) return false;
    TArray<TSharedPtr<FJsonValue>> Layouts;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Produced->NativeTypeLayoutsJson), Layouts)) return false;
    auto Manifest = MakeShared<FJsonObject>();
    Manifest->SetNumberField(TEXT("schemaVersion"), 1);
    Manifest->SetStringField(TEXT("format"), TEXT("soloas-module-cache-set-v1"));
    Manifest->SetStringField(TEXT("buildIdentity"), Produced->BuildIdentity);
    Manifest->SetStringField(TEXT("configurationIdentity"), Produced->ConfigurationIdentity);
    Manifest->SetStringField(TEXT("setGuid"), Produced->SetGuid.ToString(EGuidFormats::Digits));
    Manifest->SetArrayField(TEXT("modules"), Entries);
    Manifest->SetArrayField(TEXT("nativeTypeLayouts"), Layouts);
    FString Text;
    if (!FJsonSerializer::Serialize(Manifest, TJsonWriterFactory<>::Create(&Text)))
    { Error = TEXT("Cache producer manifest serialization failed"); return false; }
    FTCHARToUTF8 Encoded(*Text);
    Produced->Manifest.Append(reinterpret_cast<const uint8*>(Encoded.Get()), Encoded.Length());
    Output = MoveTemp(Produced);
    return true;
}

bool FPreparedModuleCacheSet::SealNativeLayouts(asIScriptEngine* Engine,
    TConstArrayView<AngelscriptCoreExtensionPoints::FVerifiedCacheFileView> Files, FString& Json, FString& Error)
{
    Error.Reset();
    TMap<FString, FCacheNativeLayout> Layouts;
    if (!Engine || Files.IsEmpty()) { Error = TEXT("Native layout sealing needs a producer VM and cache files"); return false; }
    for (const auto& File : Files)
    {
        TArray<uint8> Bytes;
        Bytes.Append(File.Bytes.GetData(), File.Bytes.Num());
        const FString Identity = TEXT("blake3:") + LexToString(FBlake3::HashBuffer(Bytes.GetData(), Bytes.Num()));
        if (Identity != File.ContentIdentity) { Error = TEXT("Producer cache content identity does not match"); return false; }
        FGuid Guid;
        FMemoryReader Header(Bytes, true);
        Header << Guid;
        if (Header.IsError() || !Guid.IsValid()) { Error = TEXT("Producer cache GUID is invalid"); return false; }
        auto Data = Decode(Engine, Bytes, Guid, Error);
        if (!Data) return false;
        TSet<int64> Visiting;
        for (const auto& Ref : Data->Reader->TypeReferences)
            if (!ResolveProducerCacheType(*Data->Reader, Ref.Key, Visiting, Error)) return false;
        if (!AddCacheNativeLayouts(*Data->Reader, Layouts, Error)) return false;
    }
    TArray<FString> Keys;
    Layouts.GetKeys(Keys);
    Keys.Sort();
    TArray<TSharedPtr<FJsonValue>> Rows;
    for (const auto& Key : Keys)
    {
        const auto& Layout = Layouts.FindChecked(Key);
        auto Row = MakeShared<FJsonObject>();
        Row->SetStringField(TEXT("declaration"), Key);
        Row->SetNumberField(TEXT("size"), Layout.Size);
        Row->SetNumberField(TEXT("alignment"), Layout.Alignment);
        Row->SetStringField(TEXT("flags"), FString::Printf(TEXT("0x%016llx"), Layout.Flags));
        Rows.Add(MakeShared<FJsonValueObject>(Row));
    }
    FString Output;
    if (!FJsonSerializer::Serialize(Rows, TJsonWriterFactory<>::Create(&Output)))
    { Error = TEXT("Native layout manifest serialization failed"); return false; }
    Json = MoveTemp(Output);
    return true;
}

namespace
{
TArray<TUniquePtr<FPreparedModuleCacheSet>>* ApplyingCacheMembers = nullptr;
TMap<asCModule*, FAngelscriptPrecompiledData*> ApplyingCacheReaders;

asCModule* CacheReferenceModule(FAngelscriptPrecompiledData& Data, const FStringInArchive& Name)
{
    for (const auto& Entry : ApplyingCacheReaders)
        if (Entry.Key->GetBaseModuleName() == *Name) return Entry.Key;
    return static_cast<asCModule*>(Data.Engine->GetModule(*Name, asGM_ONLY_IF_EXISTS));
}

bool CacheDependency(const FAngelscriptPrecompiledData& Data, const FStringInArchive& Name, FString& Error)
{
    if (Name.Len() == 0 || FCStringAnsi::Strcmp(*Name, "$__T__") == 0) return true;
    const auto& Module = Data.Modules.CreateConstIterator().Value();
    if (FCStringAnsi::Strcmp(*Name, *Module.ModuleName) == 0 || Module.Dependencies.Contains(Name.UnrealString())) return true;
    Error = TEXT("Cache references an undeclared module dependency: ") + Name.UnrealString();
    return false;
}

bool ResolveCacheType(FPreparedModuleCacheSet& Member, int64 Id, TSet<int64>& Visiting, FString& Error)
{
    auto& Data = *Member.Reader;
    if (!Id || Data.CachedPointerReferences.Contains(Id)) return true;
    const auto* Ref = Data.TypeReferences.Find(Id);
    if (!Ref || Visiting.Contains(Id)) { Error = TEXT("Cyclic or missing cache type reference"); return false; }
    if (!CacheDependency(Data, Ref->Module, Error)) return false;
    Visiting.Add(Id);
    ON_SCOPE_EXIT { Visiting.Remove(Id); };
    for (const auto& Sub : Ref->SubTypes)
        if (!ResolveCacheType(Member, Sub.TypeInfo.OldReference, Visiting, Error)) return false;
    auto* Namespace = Data.GetNamespace(Ref->Namespace);
    asCTypeInfo* Type = nullptr;
    if (FCStringAnsi::Strcmp(*Ref->Module, "$__T__") == 0)
    {
        auto* Base = CastToObjectType(static_cast<asCTypeInfo*>(Data.Engine->GetTypeInfo(*Ref->Namespace, Data.Engine->defaultNamespace)));
        if (Base) for (asUINT I = 0; I < Base->templateSubTypes.GetLength(); ++I)
        {
            auto* Candidate = Base->templateSubTypes[I].GetTypeInfo();
            if (Candidate && Candidate->name == *Ref->Name) { Type = Candidate; break; }
        }
    }
    else if (Ref->Module.Len() && Ref->SubTypes.IsEmpty())
    {
        auto* Module = CacheReferenceModule(Data, Ref->Module);
        if (Module) Type = Module->GetType(*Ref->Name, Namespace);
    }
    else
    {
        Type = static_cast<asCTypeInfo*>(Data.Engine->GetTypeInfo(*Ref->Name, Namespace));
        if (!Type && FCStringAnsi::Strcmp(*Ref->Name, "$obj") == 0) Type = &Data.Engine->scriptTypeBehaviours;
        if (!Type && FCStringAnsi::Strcmp(*Ref->Name, "$func") == 0) Type = &Data.Engine->functionBehaviours;
    }
    if (!Type) { Error = TEXT("Cache type does not exist: ") + Ref->Name.UnrealString(); return false; }
    if (!Ref->SubTypes.IsEmpty())
    {
        auto* Base = CastToObjectType(Type);
        if (!Base || !(Base->flags & asOBJ_TEMPLATE) || int(Base->templateSubTypes.GetLength()) != Ref->SubTypes.Num())
        { Error = TEXT("Cache template arity does not match the native declaration"); return false; }
        asCArray<asCDataType> SubTypes;
        SubTypes.SetLength(Ref->SubTypes.Num());
        for (int32 I = 0; I < Ref->SubTypes.Num(); ++I) Ref->SubTypes[I].Create(Data, SubTypes[I]);
        asCString Reason;
        Type = Data.Engine->GetTemplateInstanceType(Base, SubTypes, nullptr, &Reason);
        if (!Type) { Error = TEXT("Cache template creation rejected: ") + FString(UTF8_TO_TCHAR(Reason.AddressOf())); return false; }
        // Unlike the fork's startup loader, a removable set owns this borrow.
        Type->AddRef();
        Member.TemplateHolds.Add(Type);
    }
    Data.CachedPointerReferences.Add(Id, Type);
    Type->GetTypeId();
    return true;
}
}

bool FPreparedModuleCacheSet::IsApplying(const FAngelscriptPrecompiledData* Reader)
{
    if (!ApplyingCacheMembers) return false;
    if (!Reader) return true;
    for (const auto& Member : *ApplyingCacheMembers) if (Member->Reader.Get() == Reader) return true;
    return false;
}
void FPreparedModuleCacheSet::BeginApplication(TArray<TUniquePtr<FPreparedModuleCacheSet>>& Members)
{
    check(!ApplyingCacheMembers && ApplyingCacheReaders.IsEmpty());
    ApplyingCacheMembers = &Members;
}
void FPreparedModuleCacheSet::EndApplication()
{
    ApplyingCacheReaders.Empty();
    ApplyingCacheMembers = nullptr;
}
FAngelscriptPrecompiledData& FPreparedModuleCacheSet::ContextForType(FAngelscriptPrecompiledData& Fallback, const asITypeInfo* Type)
{
    if (!ApplyingCacheMembers || !Type) return Fallback;
    auto* const* Owner = ApplyingCacheReaders.Find(static_cast<asCModule*>(Type->GetModule()));
    return Owner ? **Owner : Fallback;
}

bool FPreparedModuleCacheSet::ValidateCollection(const TArray<TUniquePtr<FPreparedModuleCacheSet>>& Members, FString& Error)
{
    TSet<FString> Names, Symbols;
    auto& Manager = FAngelscriptManager::Get();
    for (const auto& Member : Members)
    {
        auto& Data = *Member->Reader;
        const auto& Module = Data.Modules.CreateConstIterator().Value();
        const FString Name = Module.ModuleName.UnrealString();
        if (Manager.GetModuleByModuleName(Name) || Data.Engine->GetModule(*Module.ModuleName, asGM_ONLY_IF_EXISTS))
        { Error = TEXT("Cache loading cannot replace an existing module: ") + Name; return false; }
        for (TCHAR C : Name) if (!C) { Error = TEXT("Cache module name contains NUL"); return false; }
        if (Names.Contains(Name)) { Error = TEXT("Cache module name is repeated"); return false; }
        Names.Add(Name);
        for (int32 I = 0; I < FMath::Min(Data.StaticNames.Num(), Manager.StaticNames.Num()); ++I)
            if (FName(*Data.StaticNames[I].UnrealString()) != Manager.StaticNames[I])
            { Error = TEXT("Cache static-name dictionary is incompatible with the live VM prefix"); return false; }
        for (const auto& Peer : Members)
            for (int32 I = 0; I < FMath::Min(Data.StaticNames.Num(), Peer->Reader->StaticNames.Num()); ++I)
                if (Data.StaticNames[I] != *Peer->Reader->StaticNames[I])
                { Error = TEXT("Cache members have conflicting static-name dictionaries"); return false; }
        auto Symbol = [&](const FStringInArchive& Namespace, const FStringInArchive& Local)
        {
            const FString Key = Namespace.UnrealString() + TEXT("::") + Local.UnrealString();
            if (Local.Len() == 0 || Symbols.Contains(Key) || Manager.GetClass(Local.UnrealString())
                || (Data.Engine->FindNameSpace(*Namespace) && Data.Engine->GetTypeInfo(*Local, Data.Engine->FindNameSpace(*Namespace)))) return false;
            Symbols.Add(Key);
            return true;
        };
        TSet<uint32> FunctionIds;
        auto Function = [&](const FAngelscriptPrecompiledFunction& F)
        {
            if (FunctionIds.Contains(F.Id) || F.ByteCode.IsEmpty() || F.StackNeeded < 0 || F.VariableSpace < 0) return false;
            FunctionIds.Add(F.Id);
            if (F.bIsUFunction && Module.StaticsClassName.Len() == 0) return false;
            return true;
        };
        for (const auto& F : Module.Functions) if (!Function(F))
        { Error = TEXT("Cache global function identity, bytecode or statics carrier is invalid"); return false; }
        for (const auto& C : Module.Classes)
        {
            if (!Symbol(C.Namespace, C.ClassName) || C.BehaviorRefs.Num() != 7
                || !(C.Flags & asOBJ_SCRIPT_OBJECT)
                || (C.CodeSuperClass.Len() && !FindObject<UClass>(nullptr, UTF8_TO_TCHAR(*C.CodeSuperClass))))
            { Error = TEXT("Cache class name, native carrier or behavior table is invalid"); return false; }
            for (const auto& F : C.Methods)
            {
                if (FunctionIds.Contains(F.Id) || F.ByteCode.IsEmpty())
                { Error = TEXT("Cache method identity or bytecode is invalid"); return false; }
                FunctionIds.Add(F.Id);
            }
            for (const auto& F : C.Constructors)
            {
                if (FunctionIds.Contains(F.Id) || F.ByteCode.IsEmpty())
                { Error = TEXT("Cache constructor identity or bytecode is invalid"); return false; }
                FunctionIds.Add(F.Id);
            }
            for (int32 I = 0; I < C.BehaviorFunctions.Num(); ++I)
            {
                const auto& F = C.BehaviorFunctions[I];
                if (C.BehaviorFunctionTypes[I] != asBEHAVE_DESTRUCT || FunctionIds.Contains(F.Id) || F.ByteCode.IsEmpty())
                { Error = TEXT("Cache behavior identity or bytecode is invalid"); return false; }
                FunctionIds.Add(F.Id);
            }
        }
        for (const auto& E : Module.Enums) if (!Symbol(E.Namespace, E.Name))
        { Error = TEXT("Cache enum conflicts with an existing symbol"); return false; }
        for (const auto& Ref : Data.TypeReferences)
        {
            if (!CacheDependency(Data, Ref.Value.Module, Error)) return false;
            const auto& Type = Ref.Value;
            const bool bExternal = Type.SubTypes.Num() != 0 || (Type.Module.Len() == 0
                && FCStringAnsi::Strcmp(*Type.Name, "$obj") != 0 && FCStringAnsi::Strcmp(*Type.Name, "$func") != 0);
            if (bExternal && !Member->SignedNativeLayouts)
            { Error = TEXT("Cache native type references require a signed nativeTypeLayouts witness"); return false; }
        }
        for (const auto& Ref : Data.FunctionReferences) if (!CacheDependency(Data, Ref.Value.Module, Error)) return false;
        for (const auto& Ref : Data.GlobalReferences) if (!CacheDependency(Data, Ref.Value.Module, Error)) return false;
    }
    return true;
}

bool FPreparedModuleCacheSet::LinkTypes(FString& Error)
{
    if (!ApplyingCacheMembers) return true;
    auto SharedClasses = MakeShared<TMap<void*, const FAngelscriptPrecompiledClass*>>();
    for (const auto& Member : *ApplyingCacheMembers)
    {
        auto& Data = *Member->Reader;
        const auto& Cached = Data.Modules.CreateConstIterator().Value();
        auto* Module = Data.ModuleDesc.IsValid() ? Data.ModuleDesc->ScriptModule : nullptr;
        if (!Module || Module->GetBaseModuleName() != *Cached.ModuleName)
        { Error = TEXT("Staged cache module is missing"); return false; }
        ApplyingCacheReaders.Add(Module, &Data);
        for (const auto& Entry : *Data.ClassesLoadedFromPrecompiledData) SharedClasses->Add(Entry.Key, Entry.Value);
    }
    for (const auto& Member : *ApplyingCacheMembers) Member->Reader->ClassesLoadedFromPrecompiledData = SharedClasses;
    for (const auto& Member : *ApplyingCacheMembers)
    {
        TSet<int64> Visiting;
        for (const auto& Ref : Member->Reader->TypeReferences)
            if (!ResolveCacheType(*Member, Ref.Key, Visiting, Error)) return false;
    }
    // Class layout recursively visits parents and by-value members. Refuse a
    // recursive layout before the fork loader can enter its assertion paths.
    TSet<asCTypeInfo*> Complete, Visiting;
    auto Layout = [&](auto&& Self, asCTypeInfo* Info) -> bool
    {
        if (!Info || Complete.Contains(Info)) return true;
        if (Visiting.Contains(Info)) { Error = TEXT("Cache contains a cyclic value layout"); return false; }
        auto* Type = CastToObjectType(Info);
        if (!Type) return true;
        Visiting.Add(Info);
        ON_SCOPE_EXIT { Visiting.Remove(Info); };
        if (const auto* Cached = SharedClasses->Find(Info))
        {
            auto& Data = ContextForType(*(*ApplyingCacheMembers)[0]->Reader, Info);
            auto* Parent = Data.GetTypeInfo((*Cached)->DerivedFrom);
            auto* Shadow = Data.GetTypeInfo((*Cached)->ShadowType);
            if ((Parent && !CastToObjectType(Parent)) || (Shadow && !CastToObjectType(Shadow))
                || (Shadow && !(Info->flags & asOBJ_VALUE) && !Shadow->GetUserData())
                || !Self(Self, Parent)) { Error = TEXT("Cache inheritance or native class carrier is invalid"); return false; }
            if (!(Info->flags & asOBJ_VALUE))
                for (int32 I = 0; I < (*Cached)->MethodTable.Num(); ++I)
                    if ((*Cached)->MethodTable[I] == -1)
                    {
                        const auto* ParentCache = SharedClasses->Find(Parent);
                        const bool bInherited = ParentCache ? (*ParentCache)->MethodTable.IsValidIndex(I)
                            : Parent && CastToObjectType(Parent)->virtualFunctionTable.GetLength() > asUINT(I)
                                && CastToObjectType(Parent)->virtualFunctionTable[I];
                        if (!bInherited) { Error = TEXT("Cache virtual slot has no parent implementation"); return false; }
                    }
            for (const auto& Property : (*Cached)->Properties)
                if (!Property.Type.bIsObjectHandle && !Property.Type.bIsReference
                    && !Self(Self, Data.GetTypeInfo(Property.Type.TypeInfo))) return false;
        }
        else if (Type->flags & asOBJ_TEMPLATE_SUBTYPE_DETERMINES_SIZE)
            for (asUINT I = 0; I < Type->templateSubTypes.GetLength(); ++I)
                if (!Self(Self, Type->templateSubTypes[I].GetTypeInfo())) return false;
        Complete.Add(Info);
        return true;
    };
    for (const auto& Entry : *SharedClasses) if (!Layout(Layout, static_cast<asCTypeInfo*>(Entry.Key))) return false;
    for (const auto& Entry : ApplyingCacheReaders)
    {
        const auto& Cached = Entry.Value->Modules.CreateConstIterator().Value();
        for (const auto& Name : Cached.Dependencies)
        {
            asCModule* Dependency = CacheReferenceModule(*Entry.Value, FStringInArchive(Name));
            if (!Dependency || Dependency == Entry.Key) { Error = TEXT("Cache module dependency is missing or self-referential"); return false; }
            Entry.Key->moduleDependencies.Add(Dependency, {0, 0, true, true});
        }
    }
    return ValidateNativeLayouts(false, Error);
}

bool FPreparedModuleCacheSet::ValidateNativeLayouts(bool bFinal, FString& Error)
{
    if (!ApplyingCacheMembers) return true;
    TMap<FString, FCacheNativeLayout> Actual;
    for (const auto& Member : *ApplyingCacheMembers)
        if (!AddCacheNativeLayouts(*Member->Reader, Actual, Error, !bFinal)) return false;
    const auto& Expected = (*ApplyingCacheMembers)[0]->SignedNativeLayouts;
    if (Actual.IsEmpty() && !Expected) return true;
    if (!Expected || Expected->Num() != Actual.Num())
    { Error = TEXT("Cache native layout witness does not match its complete reference closure"); return false; }
    for (const auto& Entry : Actual)
    {
        const auto* Signed = Expected->Find(Entry.Key);
        if (!Signed || ((bFinal || !Entry.Value.bTemplateInstance)
            && (Signed->Size != Entry.Value.Size || Signed->Alignment != Entry.Value.Alignment || Signed->Flags != Entry.Value.Flags)))
        { Error = TEXT("Cache native size/alignment/flags differ: ") + Entry.Key; return false; }
    }
    return true;
}

bool FPreparedModuleCacheSet::LinkFunctions(FString& Error)
{
    if (!ApplyingCacheMembers) return true;
    for (const auto& Member : *ApplyingCacheMembers)
    {
        auto& Data = *Member->Reader;
        for (const auto& Entry : Data.FunctionReferences)
        {
            const auto& Ref = Entry.Value;
            auto* Module = Ref.Module.Len() ? CacheReferenceModule(Data, Ref.Module) : nullptr;
            auto* Type = Ref.bIsMethod ? CastToObjectType(Data.GetTypeInfo(Ref.ObjectType)) : nullptr;
            if ((Ref.Module.Len() && !Module) || (Ref.bIsMethod && !Type))
            { Error = TEXT("Cache function owner is missing"); return false; }
            asCScriptFunction* Found = nullptr;
            for (asUINT I = 0; I < Data.Engine->scriptFunctions.GetLength(); ++I)
            {
                auto* F = Data.Engine->scriptFunctions[I];
                if (!F || F->name != *Ref.Name || F->module != Module || F->nameSpace != Data.GetNamespace(Ref.Namespace)) continue;
                if (Ref.bIsMethod && F->objectType != Type
                    && !(F->objectType == nullptr && F->returnType.GetTypeInfo() == Type)) continue;
                if (!Ref.bIsMethod && F->objectType) continue;
                if (!Ref.MatchesSignature(Data, F)) continue;
                if (Found && Found != F) { Error = TEXT("Cache function reference is ambiguous"); return false; }
                Found = F;
            }
            if (!Found && Type && (Type->flags & asOBJ_TEMPLATE))
            {
                Type->FindMethodUntil(*Ref.Name, [&](asCScriptFunction* F)
                {
                    if (F->traits.GetTrait(asTRAIT_GENERIC_TEMPLATE_FUNCTION)) F = Data.Engine->GenerateTemplateFunction(Type, F);
                    if (F && Ref.MatchesSignature(Data, F)) { Found = F; return true; }
                    return false;
                });
            }
            if (!Found) { Error = TEXT("Cache function signature is missing: ") + Ref.Name.UnrealString(); return false; }
            Data.CachedPointerReferences.Add(Entry.Key, Found);
        }
        for (const auto& Entry : Data.GlobalReferences)
        {
            const auto& Ref = Entry.Value;
            if (Ref.bIsString) continue;
            auto* Module = Ref.Module.Len() ? CacheReferenceModule(Data, Ref.Module) : nullptr;
            auto* Property = Ref.Module.Len() ? (Module ? Module->scriptGlobals.FindFirst(*Ref.Name, Data.GetNamespace(Ref.Namespace)) : nullptr)
                : Data.Engine->registeredGlobalPropTable.FindFirst(*Ref.Name, Data.GetNamespace(Ref.Namespace));
            if (!Property || !Property->memory) { Error = TEXT("Cache global reference is missing: ") + Ref.Name.UnrealString(); return false; }
            Data.CachedPointerReferences.Add(Entry.Key, Property);
        }
        for (const auto& Entry : Data.PropertyReferences)
        {
            const auto& Ref = Entry.Value;
            auto* Type = CastToObjectType(static_cast<asCTypeInfo*>(Data.Engine->GetTypeInfoById(Data.GetTypeId({Ref.OldTypeId}))));
            auto* Property = Type ? Type->GetFirstProperty(*Ref.Name) : nullptr;
            if (!Property || Property->byteOffset < 0 || Property->byteOffset > MAX_int16)
            { Error = TEXT("Cache property reference is missing or its offset is not representable"); return false; }
            Data.CachedPointerReferences.Add(Entry.Key, reinterpret_cast<void*>(SIZE_T(Property->byteOffset)));
        }
    }
    // Factories are linked only after all peers' functions exist and every
    // function reference has been checked. No loader assertion performs admission.
    for (const auto& Member : *ApplyingCacheMembers)
    {
        auto& Data = *Member->Reader;
        const auto& Module = Data.Modules.CreateConstIterator().Value();
        for (int32 I = 0; I < Module.Classes.Num(); ++I)
            for (const auto& Ref : Module.Classes[I].FactoryRefs)
                Module.ClassTypes[I]->beh.factories.PushLast(Data.GetFunctionId(Ref, true, true));
    }
    return true;
}

FPreparedModuleCacheSet::~FPreparedModuleCacheSet()
{
    for (auto* Type : TemplateHolds) Type->Release();
	if (Reader)
	{
		// Archive strings borrow LoadedData. Destroy their containers first.
		Reader->Modules.Empty();
		Reader->TypeReferences.Empty();
		Reader->FunctionReferences.Empty();
		Reader->GlobalReferences.Empty();
		Reader->PropertyReferences.Empty();
		Reader->StaticNames.Empty();
		Reader.Reset();
	}
}
                                                                                                     

struct FAppliedFunctionSignature
{
	asCString funcName;
	asCDataType returnType;
	asCArray<asCDataType> params;
	asCArray<asETypeModifiers> inOutFlags;
	asCArray<asCString*> defaultArgs;
	asSNameSpace* ns = nullptr;
};

void FAngelscriptPrecompiledDataType::InitFrom(FAngelscriptPrecompiledData& Context, asCDataType& DataType)
{
	bIsReference = DataType.IsReference();
	bIsObjectConst = DataType.IsObjectConst();
	bIsConstHandle = DataType.IsReadOnly();
	bIsObjectHandle = DataType.IsObjectHandle();
	bIsAuto = DataType.IsAuto();
	bIfHandleThenConst = DataType.HasIfHandleThenConst();
	TokenType = (int32)DataType.GetTokenType();
	TypeInfo = Context.ReferenceTypeInfo(DataType.GetTypeInfo());
}

void FAngelscriptPrecompiledDataType::Create(FAngelscriptPrecompiledData& Context, class asCDataType& DataType) const
{
	if (bIsAuto)
	{
		DataType = asCDataType::CreateAuto(bIsObjectConst);
		if (bIsObjectHandle)
		{
			DataType.MakeHandle(true);
			DataType.MakeReadOnly(bIsConstHandle);
		}
		if (bIsReference)
			DataType.MakeReference(true);
	}
	else if (!TypeInfo.IsNull())
	{
		if (bIsObjectHandle)
		{
			DataType = asCDataType::CreateObjectHandle(Context.GetTypeInfo(TypeInfo), bIsConstHandle);
			DataType.MakeHandleToConst(bIsObjectConst);
		}
		else
		{
			DataType = asCDataType::CreateType(Context.GetTypeInfo(TypeInfo), bIsObjectConst);
		}

		if (bIsReference)
			DataType.MakeReference(true);
		if (bIfHandleThenConst)
			DataType.SetIfHandleThenConst(true);
	}
	else
	{
		DataType = asCDataType::CreatePrimitive((eTokenType)TokenType, bIsObjectConst);
		if (bIsReference)
			DataType.MakeReference(true);
	}
}

struct FAngelscriptBytecodeReferencer
{
	FAngelscriptPrecompiledData& Context;
	TArray<asCGlobalProperty*, TInlineAllocator<8>> ReferencedProperties;

	FAngelscriptBytecodeReferencer(FAngelscriptPrecompiledData& InContext)
		: Context(InContext)
	{
	}

	void StoreGlobalPtr(asPWORD& GPtr)
	{
		auto Ref = Context.ReferenceGlobalVariable((void*)GPtr);
		check(Ref.OldReference == (int64)GPtr);
	}

	void LoadGlobalPtr(asPWORD& GPtr)
	{
		asCGlobalProperty* Property = nullptr;
		GPtr = (asPWORD)Context.GetGlobalVariable(FAngelscriptPrecompiledReference{ (int64)GPtr }, &Property);

		if (Property != nullptr && !ReferencedProperties.Contains(Property))
		{
			Property->AddRef();
			ReferencedProperties.Add(Property);
		}
	}

	void StoreFunctionId(int& Id)
	{
		auto Ref = Context.ReferenceFunctionId(Id);
		check(Ref.OldReference == (int64)Id);
	}

	void LoadFunctionId(int& Id)
	{
		Id = Context.GetFunctionId(FAngelscriptPrecompiledReference{ (int64)Id }, true);
	}

	void StoreFunctionPtr(asPWORD& Function)
	{
		auto Ref = Context.ReferenceFunction((asCScriptFunction*)Function);
		check(Ref.OldReference == (int64)Function);
	}

	void LoadFunctionPtr(asPWORD& Function)
	{
		Function = (asPWORD)Context.GetFunction(FAngelscriptPrecompiledReference{ (int64)Function }, true);
	}

	void StoreTypeInfo(asPWORD& TypeInfo)
	{
		auto Ref = Context.ReferenceTypeInfo((asITypeInfo*)TypeInfo);
		check(Ref.OldReference == (int64)TypeInfo);
	}

	void LoadTypeInfo(asPWORD& TypeInfo)
	{
		TypeInfo = (asPWORD)Context.GetTypeInfo(FAngelscriptPrecompiledReference{ (int64)TypeInfo }, true);
	}

	void StoreTypeId(int& Id)
	{
		auto Ref = Context.ReferenceTypeId(Id);
		check(Ref.OldReference == (int64)Id);
	}

	void LoadTypeId(int& Id)
	{
		Id = Context.GetTypeId(FAngelscriptPrecompiledReference{ (int64)Id }, true);
	}

	void Store(asDWORD* bc, int32 SizeDWords)
	{
		FAngelscriptScopeTotalTimer Timer(TIMER_ProcessBytecode);

		asDWORD* bc_End = bc + SizeDWords;
		while (bc < bc_End)
		{
			asEBCInstr Instr = (asEBCInstr)*(asBYTE*)bc;

			// Check which references to process in the bytecode
			switch (Instr)
			{
			case asBC_PshGPtr:
			case asBC_PshG4:
			case asBC_LdGRdR4:
			case asBC_CpyVtoG4:
			case asBC_CpyGtoV4:
			case asBC_LDG:
			case asBC_PGA:
			case asBC_SetG4:
				StoreGlobalPtr(asBC_PTRARG(bc));
			break;
			case asBC_CALL:
			case asBC_CALLBND:
			case asBC_CALLINTF:
				StoreFunctionId(asBC_INTARG(bc));
			break;
			case asBC_CopyScript:
			case asBC_FinConstruct:
			case asBC_FREE:
			case asBC_DestructScript:
			case asBC_OBJTYPE:
				StoreTypeInfo(asBC_PTRARG(bc));
			break;
			case asBC_COPY:
				StoreTypeId(asBC_INTARG(bc));
			break;
			case asBC_STR:
				check(false);
			break;
			case asBC_CALLSYS:
			case asBC_FuncPtr:
			case asBC_Thiscall1:
				StoreFunctionPtr(asBC_PTRARG(bc));
			break;
			case asBC_ALLOC:
				StoreTypeInfo(asBC_PTRARG(bc));
				StoreFunctionId(asBC_INTARG(bc + AS_PTR_SIZE));
			break;
			case asBC_TYPEID:
			case asBC_Cast:
				StoreTypeId(asBC_INTARG(bc));
			break;
			case asBC_ADDSi:
			case asBC_LoadThisR:
			case asBC_PshThisMemObj:
			case asBC_PshThisMemRef:
			{
				asCObjectProperty* Property = nullptr;
				asCObjectType* InType = nullptr;
				Context.ReferenceProperty(asBC_SWORDARG0(bc), asBC_INTARG(bc), &Property, &InType);
				asBC_INTARG(bc) = InType->GetTypeId();
			}
			break;
			case asBC_LoadRObjR:
			case asBC_LoadVObjR:
			case asBC_PshVMemObj:
			case asBC_PshVMemRef:
			case asBC_PSFVMemRef:
			{
				asCObjectProperty* Property = nullptr;
				asCObjectType* InType = nullptr;
				Context.ReferenceProperty(
					asBC_SWORDARG1(bc),
					*(int*)(bc+2),
					&Property, &InType);
				*(int*)(bc+2) = InType->GetTypeId();
			}
			break;
			case asBC_SetListType:
				StoreTypeId(asBC_INTARG(bc+1));
			break;
			}

			// Advance bytecode pointer
			int32 InstrSize = asBCTypeSize[asBCInfo[Instr].type];
			bc += InstrSize;
		}
	}

	void Load(asDWORD* bc, int32 SizeDWords)
	{
		FAngelscriptScopeTotalTimer Timer(TIMER_ProcessBytecode);

		asDWORD* bc_End = bc + SizeDWords;
		while (bc < bc_End)
		{
			asEBCInstr Instr = (asEBCInstr)*(asBYTE*)bc;

			// Check which references to process in the bytecode
			switch (Instr)
			{
			case asBC_PshGPtr:
			case asBC_PshG4:
			case asBC_LdGRdR4:
			case asBC_CpyVtoG4:
			case asBC_CpyGtoV4:
			case asBC_LDG:
			case asBC_PGA:
			case asBC_SetG4:
				LoadGlobalPtr(asBC_PTRARG(bc));
			break;
			case asBC_CALL:
			case asBC_CALLBND:
			case asBC_CALLINTF:
				LoadFunctionId(asBC_INTARG(bc));
			break;
			case asBC_CopyScript:
			case asBC_FinConstruct:
			case asBC_FREE:
			case asBC_DestructScript:
			case asBC_OBJTYPE:
				LoadTypeInfo(asBC_PTRARG(bc));
			break;
			case asBC_COPY:
				LoadTypeId(asBC_INTARG(bc));
				asBC_SWORDARG0(bc) = Context.GetTypeSize(asBC_INTARG(bc), asBC_SWORDARG0(bc));
			break;
			case asBC_STR:
				check(false);
			break;
			case asBC_CALLSYS:
			case asBC_FuncPtr:
			case asBC_Thiscall1:
				LoadFunctionPtr(asBC_PTRARG(bc));
			break;
			case asBC_ALLOC:
				LoadTypeInfo(asBC_PTRARG(bc));
				LoadFunctionId(asBC_INTARG(bc + AS_PTR_SIZE));
			break;
			case asBC_TYPEID:
			case asBC_Cast:
				LoadTypeId(asBC_INTARG(bc));
			break;
			case asBC_SetListType:
				LoadTypeId(asBC_INTARG(bc+1));
			break;
			case asBC_ADDSi:
			case asBC_LoadThisR:
			case asBC_PshThisMemObj:
			case asBC_PshThisMemRef:
			{
				int OldOffset = asBC_SWORDARG0(bc);
				int OldTypeId = asBC_INTARG(bc);

				short NewOffset = Context.GetPropertyOffset(OldOffset, OldTypeId);

				asBC_SWORDARG0(bc) = NewOffset;

				// We don't use the typeid at runtime when running bytecode,
				// so no need to look it up.
				asBC_INTARG(bc) = -1;

				break;
			}
			case asBC_LoadRObjR:
			case asBC_LoadVObjR:
			case asBC_PshVMemObj:
			case asBC_PshVMemRef:
			case asBC_PSFVMemRef:
			{
				int OldOffset = asBC_SWORDARG1(bc);
				int OldTypeId = *(int*)(bc+2);

				short NewOffset = Context.GetPropertyOffset(OldOffset, OldTypeId);

				asBC_SWORDARG1(bc) = NewOffset;

				// We don't use the typeid at runtime when running bytecode,
				// so no need to look it up.
				*(int*)(bc+2) = -1;

				break;
			}
                                                                                                                         
                                                                                                                       
			}

			// Advance bytecode pointer
			int32 InstrSize = asBCTypeSize[asBCInfo[Instr].type];
			bc += InstrSize;
		}
	}
};

void FAngelscriptPrecompiledFunction::InitFrom(FAngelscriptPrecompiledData& Context, asCModule* Module, asCScriptFunction* Function)
{
	Id = Context.CreateFunctionId(Function);
	FunctionName = Function->GetName();
	Namespace = Function->GetNamespace();

	ReturnType.InitFrom(Context, Function->returnType);

	int32 ParamCount = Function->parameterTypes.GetLength();

	ParameterTypes.SetNum(ParamCount);
	ParameterNames.SetNum(ParamCount);
	ParameterFlags.SetNum(ParamCount);
	ParameterDefaultArgs.SetNum(ParamCount);

	for (int32 i = 0; i < ParamCount; ++i)
	{
		ParameterTypes[i].InitFrom(Context, Function->parameterTypes[i]);
		ParameterNames[i] = Function->CompileData->parameterNames[i].AddressOf();
		ParameterFlags[i] = (int32)Function->CompileData->inOutFlags[i];

		if (Function->CompileData->defaultArgs[i] != nullptr)
			ParameterDefaultArgs[i] = Function->CompileData->defaultArgs[i]->AddressOf();
		else
			ParameterDefaultArgs[i].Empty();
	}

	FunctionTraits = (int32)Function->traits.traits;

	auto* scriptData = Function->scriptData;
	VariableSpace = (int32)scriptData->variableSpace;

	int32 BytecodeCount = scriptData->byteCode.GetLength();
	ByteCode.SetNum(BytecodeCount);
	FMemory::Memcpy(ByteCode.GetData(), scriptData->byteCode.AddressOf(), BytecodeCount * sizeof(asDWORD));

	// Make sure all references in the bytecode are saved
	FAngelscriptBytecodeReferencer Referencer(Context);
	Referencer.Store((asDWORD*)ByteCode.GetData(), BytecodeCount);

	int32 VarCount = scriptData->objVariableTypes.GetLength();
	ObjVariableTypes.SetNum(VarCount);
	ObjVariablePos.SetNum(VarCount);
	for (int32 i = 0; i < VarCount; ++i)
	{
		ObjVariableTypes[i] = Context.ReferenceTypeInfo(scriptData->objVariableTypes[i]);
		ObjVariablePos[i] = scriptData->objVariablePos[i];
	}

	int32 VarInfoCount = scriptData->objVariableInfo.GetLength();
	VariableInfoProgramPos.SetNum(VarInfoCount);
	VariableInfoOffset.SetNum(VarInfoCount);
	VariableInfoOption.SetNum(VarInfoCount);

	for (int32 i = 0; i < VarInfoCount; ++i)
	{
		VariableInfoProgramPos[i] = scriptData->objVariableInfo[i].programPos;
		VariableInfoOffset[i] = scriptData->objVariableInfo[i].variableOffset;
		VariableInfoOption[i] = (int32)scriptData->objVariableInfo[i].option;
	}

	ObjVariablesOnHeap = scriptData->objVariablesOnHeap;
	StackNeeded = scriptData->stackNeeded;

#if !UE_BUILD_SHIPPING
	DeclaredAt = scriptData->declaredAt;

	int32 LineNumberCount = scriptData->lineNumbers.GetLength();
	LineNumbers.SetNum(LineNumberCount);
	for (int32 i = 0; i < LineNumberCount; ++i)
		LineNumbers[i] = scriptData->lineNumbers[i];
#endif

	if (Context.FunctionDesc.IsValid())
	{
		auto FunctionDesc = Context.FunctionDesc;
		bIsUFunction = true;

		for (auto Elem : FunctionDesc->Meta)
		{
			MetaSpec.Add(Elem.Key.ToString());
			MetaValues.Add(Elem.Value);
		}

		if (FunctionDesc->OriginalFunctionName.Len() != 0)
			UnrealFunctionName = FunctionDesc->OriginalFunctionName;
		else
			UnrealFunctionName = FunctionDesc->FunctionName;

		bBlueprintCallable = FunctionDesc->bBlueprintCallable;
		bBlueprintOverride = FunctionDesc->bBlueprintOverride;
		bBlueprintEvent = FunctionDesc->bBlueprintEvent;
		bBlueprintPure = FunctionDesc->bBlueprintPure;
		bNetFunction = FunctionDesc->bNetFunction;
		bNetMulticast = FunctionDesc->bNetMulticast;
		bNetClient = FunctionDesc->bNetClient;
		bNetServer = FunctionDesc->bNetServer;
		bNetValidate = FunctionDesc->bNetValidate;
		bUnreliable = FunctionDesc->bUnreliable;
		bBlueprintAuthorityOnly = FunctionDesc->bBlueprintAuthorityOnly;
		bExec = FunctionDesc->bExec;
		bCanOverrideEvent = FunctionDesc->bCanOverrideEvent;
		bDevFunction = FunctionDesc->bDevFunction;
		bIsStatic = FunctionDesc->bIsStatic;
		bIsConstMethod = FunctionDesc->bIsConstMethod;
		bThreadSafe = FunctionDesc->bThreadSafe;
		bIsNoOp = FunctionDesc->bIsNoOp;
	}
	else
	{
		bIsUFunction = false;
	}
}

asCScriptFunction* FAngelscriptPrecompiledFunction::Create(FAngelscriptPrecompiledData& Context, asCModule* Module, bool bArenaAllocation) const
{
	FAngelscriptScopeTotalTimer Timer(TIMER_CreateFunction);

	asCScriptFunction* Function;
                                                                                                       
	if (bArenaAllocation && GScopedScriptPreallocatedMemStack == nullptr && !FPreparedModuleCacheSet::IsApplying(&Context))
                                                                                                     
	{
                                                                                                              
                                                                                                                      
#if UE_VERSION_OLDER_THAN(5, 6, 0)
		int Index = ScriptFunctionArena.Add(1);
		Function = ScriptFunctionArena[Index].GetTypedPtr();
#else
		int Index = ScriptFunctionArena.Emplace();
		Function = &ScriptFunctionArena[Index].GetUnchecked();
#endif
// SOLOAS-COMPAT-END
                                                                                                            
		new(Function) asCScriptFunction(Context.Engine, Module, asFUNC_DUMMY);
	}
	else
	{
		Function = asNEW(asCScriptFunction)(Context.Engine, Module, asFUNC_DUMMY);
	}

	Function->funcType = asFUNC_SCRIPT;

	Context.MapFunctionId(Function, Id);

	Function->name = *FunctionName;
	Function->nameSpace = Context.GetNamespace(Namespace);

	ReturnType.Create(Context, Function->returnType);
	Context.AddRefTo(Function->returnType);
	Context.ProcessProperties(Function->returnType.GetTypeInfo());

	int32 ParamCount = ParameterTypes.Num();
	Function->parameterTypes.SetLength(ParamCount);
	Function->CompileData->parameterNames.SetLength(ParamCount);
	Function->CompileData->inOutFlags.SetLength(ParamCount);
	Function->CompileData->defaultArgs.SetLength(ParamCount);

	{
		FAngelscriptScopeTotalTimer SubTimer(TIMER_CreateParameters);
		for (int32 i = 0; i < ParamCount; ++i)
		{
			ParameterTypes[i].Create(Context, Function->parameterTypes[i]);
			Context.AddRefTo(Function->parameterTypes[i]);
			Context.ProcessProperties(Function->parameterTypes[i].GetTypeInfo());

			Function->CompileData->parameterNames[i] = *ParameterNames[i];
			Function->CompileData->inOutFlags[i] = (asETypeModifiers)ParameterFlags[i];

			Function->CompileData->defaultArgs[i] = nullptr;
			if (!Context.bMinimizeMemoryUsage && ParameterDefaultArgs[i].Len() != 0)
				Function->CompileData->defaultArgs[i] = asNEW(asCString)(*ParameterDefaultArgs[i]);
		}
	}

	Function->traits.traits = (asDWORD)FunctionTraits;

	bool bHasJITFunctions = false;
	auto& JITDatabase = FJITDatabase::Get();
	auto* JITFunctions = JITDatabase.Functions.Find(Id);
                                                                                                       
    if (JITFunctions != nullptr && !FAngelscriptManager::bScriptDevelopmentMode
        && !FPreparedModuleCacheSet::IsApplying(&Context))
                                                                                                     
	{
		Function->jitFunction = JITFunctions->VMEntry;
		Function->jitFunction_ParmsEntry = JITFunctions->ParmsEntry;
		Function->jitFunction_Raw= JITFunctions->RawFunction;
                                                                                                  
		Function->ExecutionBudgetVersion = JITFunctions->ExecutionBudgetVersion;
		Function->ExecutionBudgetCleanupOffset = JITFunctions->ExecutionBudgetCleanupOffset;
		Function->ExecutionBudgetNormalTailOffset = JITFunctions->ExecutionBudgetNormalTailOffset;
		AngelscriptCoreExtensionPoints::Private::BindExecutionBudgetJIT(Function);
                                                                                                
		bHasJITFunctions = true;
	}

	// If valid JIT data exists, generated functions don't load script data,
	// this is needed because generated functions don't have their JIT functions
	// registered themselves.
                                                                                                       
    if (!bHasJITFunctions && Function->traits.GetTrait(asTRAIT_GENERATED_FUNCTION)
        && !JITDatabase.Functions.IsEmpty() && !FPreparedModuleCacheSet::IsApplying(&Context))
                                                                                                     
	{
		bHasJITFunctions = true;
	}

	if (!bHasJITFunctions)
	{
		Function->AllocateScriptFunctionData();
		auto* scriptData = Function->scriptData;

		{
			FAngelscriptScopeTotalTimer SubTimer(TIMER_LoadBytecode);
			scriptData->byteCode.SetLength(ByteCode.Num());
			FMemory::Memcpy(scriptData->byteCode.AddressOf(), ByteCode.GetData(), ByteCode.Num() * sizeof(asDWORD));
		}

		scriptData->variableSpace = VariableSpace;

		int32 VarCount = ObjVariableTypes.Num();
		scriptData->objVariableTypes.SetLength(VarCount);
		scriptData->objVariablePos.SetLength(VarCount);
		for (int32 i = 0; i < VarCount; ++i)
		{
			scriptData->objVariableTypes[i] = Context.GetTypeInfo(ObjVariableTypes[i], true);
			scriptData->objVariablePos[i] = ObjVariablePos[i];
		}

		scriptData->objVariablesOnHeap = ObjVariablesOnHeap;
		scriptData->stackNeeded = StackNeeded;

		int32 VarInfoCount = VariableInfoProgramPos.Num();
		scriptData->objVariableInfo.SetLength(VarInfoCount);

		for (int32 i = 0; i < VarInfoCount; ++i)
		{
			scriptData->objVariableInfo[i].programPos = VariableInfoProgramPos[i];
			scriptData->objVariableInfo[i].variableOffset = VariableInfoOffset[i];
			scriptData->objVariableInfo[i].option = (asEObjVarInfoOption)VariableInfoOption[i];
		}

		scriptData->declaredAt = DeclaredAt;
		scriptData->scriptSectionIdx = Context.GetScriptSection();

		int32 LineNumberCount = LineNumbers.Num();
		scriptData->lineNumbers.SetLength(LineNumberCount);
		for (int32 i = 0; i < LineNumberCount; ++i)
			scriptData->lineNumbers[i] = LineNumbers[i];
	}

	return Function;
}

void FAngelscriptPrecompiledFunction::Process(FAngelscriptPrecompiledData& Context, asCScriptFunction* Function) const
{
	// Replace references in the bytecode with their current versions
	if (Function->scriptData != nullptr)
	{
		FAngelscriptBytecodeReferencer Referencer(Context);
		Referencer.Load(Function->scriptData->byteCode.AddressOf(), Function->scriptData->byteCode.GetLength());
	}
}

void FAngelscriptPrecompiledFunctionSignature::InitFrom(FAngelscriptPrecompiledData& Context, class asCScriptFunction* Function)
{
	Name = Function->GetName();
	Namespace = Function->GetNamespace();

	ReturnType.InitFrom(Context, Function->returnType);

	int32 ParamCount = Function->parameterTypes.GetLength();

	ParameterTypes.SetNum(ParamCount);
	ParameterFlags.SetNum(ParamCount);
	ParameterDefaultArgs.SetNum(ParamCount);

	for (int32 i = 0; i < ParamCount; ++i)
	{
		ParameterTypes[i].InitFrom(Context, Function->parameterTypes[i]);
		ParameterFlags[i] = (int32)Function->CompileData->inOutFlags[i];

		if (Function->CompileData->defaultArgs[i] != nullptr)
			ParameterDefaultArgs[i] = Function->CompileData->defaultArgs[i]->AddressOf();
		else
			ParameterDefaultArgs[i].Empty();
	}
}

void FAngelscriptPrecompiledFunctionSignature::Create(FAngelscriptPrecompiledData& Context, FAppliedFunctionSignature& Sig) const
{
	FAngelscriptScopeTotalTimer Timer(TIMER_CreateFunctionSignature);

	Sig.funcName = *Name;
	Sig.ns = Context.GetNamespace(Namespace);

	ReturnType.Create(Context, Sig.returnType);

	int32 ParamCount = ParameterTypes.Num();
	Sig.params.SetLength(ParamCount);
	Sig.inOutFlags.SetLength(ParamCount);
	Sig.defaultArgs.SetLength(ParamCount);

	for (int32 i = 0; i < ParamCount; ++i)
	{
		ParameterTypes[i].Create(Context, Sig.params[i]);
		Sig.inOutFlags[i] = (asETypeModifiers)ParameterFlags[i];

		Sig.defaultArgs[i] = nullptr;
		if (ParameterDefaultArgs[i].Len() != 0)
			Sig.defaultArgs[i] = asNEW(asCString)(*ParameterDefaultArgs[i]);
	}
}

void FAngelscriptPrecompiledProperty::InitFrom(FAngelscriptPrecompiledData& Context, asCObjectProperty* Property)
{
	Name = Property->name.AddressOf();
	Type.InitFrom(Context, Property->type);
	bIsPrivate = Property->isPrivate;
	bIsProtected = Property->isProtected;
                                                                                                
	bUeDelayedDestroyOwner = Property->bUeDelayedDestroyOwner;
                                                                                              

	if (Context.PropertyDesc.IsValid())
	{
		auto PropertyDesc = Context.PropertyDesc;
		bIsUnrealProperty = true;

		for (auto Elem : PropertyDesc->Meta)
		{
			MetaSpec.Add(Elem.Key.ToString());
			MetaValues.Add(Elem.Value);
		}

		bBlueprintReadable = PropertyDesc->bBlueprintReadable;
		bBlueprintWritable = PropertyDesc->bBlueprintWritable;
		bEditConst = PropertyDesc->bEditConst;
		bEditableOnDefaults = PropertyDesc->bEditableOnDefaults;
		bEditableOnInstance = PropertyDesc->bEditableOnInstance;
		bInstancedReference = PropertyDesc->bInstancedReference;
		bPersistentInstance = PropertyDesc->bPersistentInstance;
		bAdvancedDisplay = PropertyDesc->bAdvancedDisplay;
		bTransient = PropertyDesc->bTransient;
		bReplicated = PropertyDesc->bReplicated;
		bSkipReplication = PropertyDesc->bSkipReplication;
		bSkipSerialization = PropertyDesc->bSkipSerialization;
		bSaveGame = PropertyDesc->bSaveGame;
		bRepNotify = PropertyDesc->bRepNotify;
		bConfig = PropertyDesc->bConfig;
		bInterp = PropertyDesc->bInterp;
		bAssetRegistrySearchable = PropertyDesc->bAssetRegistrySearchable;
		ReplicationCondition = (int32)PropertyDesc->ReplicationCondition;
	}
	else
	{
		bIsUnrealProperty = false;
	}
}

asCObjectProperty* FAngelscriptPrecompiledProperty::Create(FAngelscriptPrecompiledData& Context) const
{
                                                                                                       
	asCObjectProperty* Property;
	if (GScopedScriptPreallocatedMemStack == nullptr && !FPreparedModuleCacheSet::IsApplying(&Context))
	{
                                                                                                              
                                                                                                                      
#if UE_VERSION_OLDER_THAN(5, 6, 0)
		int Index = ObjectPropertyArena.Add(1);
		Property = ObjectPropertyArena[Index].GetTypedPtr();
#else
		int Index = ObjectPropertyArena.Emplace();
		Property = &ObjectPropertyArena[Index].GetUnchecked();
#endif
// SOLOAS-COMPAT-END
                                                                                                            
		new(Property) asCObjectProperty();
	}
	else
	{
		Property = asNEW(asCObjectProperty)();
	}
                                                                                                     

	Property->name = *Name;
	Type.Create(Context, Property->type);
	Property->isPrivate = bIsPrivate;
	Property->isProtected = bIsProtected;
                                                                                                
	Property->bUeDelayedDestroyOwner = bUeDelayedDestroyOwner;
                                                                                              

	return Property;
}

void FAngelscriptPrecompiledClass::InitFrom(FAngelscriptPrecompiledData& Context, asCModule* Module, asCObjectType* Type)
{
	ClassName = Type->GetName();
	Namespace = Type->GetNamespace();
	Flags = (int32)Type->flags;

	int32 PropCount = Type->properties.GetLength();
	Properties.Reset();

	int32 WritePropertyOffset = 0;
	if (Type->derivedFrom != nullptr)
		WritePropertyOffset = Type->derivedFrom->size;
	else if (Type->shadowType != nullptr && !(Type->flags & asOBJ_VALUE))
		WritePropertyOffset = Type->basePropertyOffset;

	for (int32 i = 0; i < PropCount; ++i)
	{
		asCObjectProperty* Property = Type->properties[i];
		if (Property->byteOffset < WritePropertyOffset)
			continue;

		if (Context.ClassDesc.IsValid())
			Context.PropertyDesc = Context.ClassDesc->GetProperty(ANSI_TO_TCHAR(Property->name.AddressOf()));
		else
			Context.PropertyDesc = nullptr;

		Properties.Emplace_GetRef().InitFrom(Context, Property);
	}

	bool bIsStruct = (Type->flags & asOBJ_VALUE) != 0;
	if (!bIsStruct)
	{
		// Read methods from the virtual function table
		int32 MethodCount = Type->virtualFunctionTable.GetLength();
		MethodTable.Reset(MethodCount);
		Methods.Reset();
		for (int32 i = 0; i < MethodCount; ++i)
		{
			asCScriptFunction* Function = Type->virtualFunctionTable[i];
			if (Function->objectType != Type)
			{
				// Indicate that this entry is from the base class
				MethodTable.Add(-1);
			}
			else
			{
				if (Context.ClassDesc.IsValid())
					Context.FunctionDesc = Context.ClassDesc->GetMethodByScriptName(ANSI_TO_TCHAR(Function->GetName()));
				else
					Context.FunctionDesc = nullptr;

				// Actually add the method data to the method list
				MethodTable.Add(Methods.Num());
				Methods.Emplace_GetRef().InitFrom(Context, Module, Function);
			}
		}
	}
	else
	{
		// Structs don't have virtual methods, so read methods from the normal methods list
		int32 MethodCount = Type->methods.GetLength();
		Methods.SetNum(MethodCount);

		for (int32 i = 0; i < MethodCount; ++i)
		{
			auto* Function = Context.Engine->GetScriptFunction(Type->methods[i]);

			if (Context.ClassDesc.IsValid())
				Context.FunctionDesc = Context.ClassDesc->GetMethodByScriptName(ANSI_TO_TCHAR(Function->GetName()));
			else
				Context.FunctionDesc = nullptr;

			Methods[i].InitFrom(Context, Module, Function);
		}
	}

	Context.FunctionDesc = nullptr;
	Context.PropertyDesc = nullptr;

	DerivedFrom = Context.ReferenceTypeInfo(Type->derivedFrom);
	ShadowType = Context.ReferenceTypeInfo(Type->shadowType);

	auto& beh = Type->beh;
	BehaviorRefs.Reset();
	BehaviorRefs.Add(Context.ReferenceFunctionId(beh.factory));
	BehaviorRefs.Add(Context.ReferenceFunctionId(beh.listFactory));
	BehaviorRefs.Add(Context.ReferenceFunctionId(beh.copyfactory));
	BehaviorRefs.Add(Context.ReferenceFunctionId(beh.construct));
	BehaviorRefs.Add(Context.ReferenceFunctionId(beh.copyconstruct));
	BehaviorRefs.Add(Context.ReferenceFunctionId(beh.destruct));
	BehaviorRefs.Add(Context.ReferenceFunctionId(beh.copy));

	int32 ConstructorCount = beh.constructors.GetLength();
	Constructors.SetNum(ConstructorCount);
	for (int32 i = 0; i < ConstructorCount; ++i)
	{
		auto* Function = Context.Engine->GetScriptFunction(beh.constructors[i]);
		Constructors[i].InitFrom(Context, Module, Function);
	}

	int32 FactoryCount = beh.factories.GetLength();
	FactoryRefs.Reset();
	for (int32 i = 0; i < FactoryCount; ++i)
		FactoryRefs.Add(Context.ReferenceFunctionId(beh.factories[i]));

	if (beh.destruct != 0)
	{
		auto* Function = Context.Engine->GetScriptFunction(beh.destruct);
		BehaviorFunctions.Emplace_GetRef().InitFrom(Context, Module, Function);
		BehaviorFunctionTypes.Add(asBEHAVE_DESTRUCT);
	}

	// Fill preprocessor data
	if (Context.ClassDesc.IsValid())
	{
		auto ClassDesc = Context.ClassDesc;
		bIsInPreprocessor = true;

		bSuperIsCodeClass = ClassDesc->bSuperIsCodeClass;
		if (ClassDesc->CodeSuperClass != nullptr)
			CodeSuperClass = ClassDesc->CodeSuperClass->GetPathName();
		else
			CodeSuperClass.Empty();

		bAbstract = ClassDesc->bAbstract;
		bTransient = ClassDesc->bTransient;
		bHideDropdown = ClassDesc->bHideDropdown;
		bDefaultToInstanced = ClassDesc->bDefaultToInstanced;
		bEditInlineNew = ClassDesc->bEditInlineNew;
		bIsDeprecatedClass = ClassDesc->bIsDeprecatedClass;
		SuperClass = ClassDesc->SuperClass;
		ConfigName = ClassDesc->ConfigName;
		StaticClassGlobalVariableName = ClassDesc->StaticClassGlobalVariableName;
		bPlaceableOverride = ClassDesc->bPlaceable.IsSet();
		bPlaceable = ClassDesc->bPlaceable.Get(true);

		for (auto Elem : ClassDesc->Meta)
		{
			MetaSpec.Add(Elem.Key.ToString());
			MetaValues.Add(Elem.Value);
		}

		ComposeOntoClassName = ClassDesc->ComposeOntoClass;
	}
	else
	{
		bIsInPreprocessor = false;
	}
}

static inline bool ShouldDestructProperty(asCObjectProperty* prop)
{
	if (prop->type.IsObject())
	{
		// Destroy the object
		asCObjectType *propType = (asCObjectType*)(prop->type.GetTypeInfo());
		if (prop->type.IsReference() || propType->flags & asOBJ_REF)
		{
		}
		else if (propType->flags & asOBJ_SCRIPT_OBJECT)
		{
			return true;
		}
		else
		{
			if (propType->beh.destruct)
				return true;
		}
	}
	else if (prop->type.IsFuncdef())
	{
		return true;
	}
	return false;
}

asCObjectType* FAngelscriptPrecompiledClass::Create(FAngelscriptPrecompiledData& Context, asCModule* Module) const
{
	FAngelscriptScopeTotalTimer Timer(TIMER_CreateClass);

                                                                                                       
	asCObjectType* Type;
	if (GScopedScriptPreallocatedMemStack == nullptr && !FPreparedModuleCacheSet::IsApplying(&Context))
	{
                                                                                                          
                                                                                                                      
#if UE_VERSION_OLDER_THAN(5, 6, 0)
		int Index = ObjectTypeArena.Add(1);
		Type = ObjectTypeArena[Index].GetTypedPtr();
#else
		int Index = ObjectTypeArena.Emplace();
		Type = &ObjectTypeArena[Index].GetUnchecked();
#endif
// SOLOAS-COMPAT-END
                                                                                                        
		new(Type) asCObjectType(Context.Engine);
	}
	else
	{
		Type = asNEW(asCObjectType)(Context.Engine);
	}
                                                                                                     

	// Allocate a new typeid for this type in the engine
#if WITH_EDITOR
	Type->typeId = Context.Engine->typeIdSeqNbr++;
	Context.Engine->mapTypeIdToTypeInfo.Add(Type->typeId, Type);
#else
	Type->typeId = Context.Engine->typeIdToTypeInfo.Num() + asTYPEID_LAST_PRIMITIVE + 1;
	Context.Engine->typeIdToTypeInfo.Add(Type);
#endif

	Type->name = *ClassName;
	Type->nameSpace = Context.GetNamespace(Namespace);

	Type->flags = (asDWORD)Flags;
	Type->size = -1;

	Type->module = Module;

	Module->classTypes.PushLast(Type);
	Module->allLocalTypes.Add(Type);
	Context.Engine->allScriptDeclaredTypes.Add(Type);

	return Type;
}

void FAngelscriptPrecompiledClass::ProcessProperties(FAngelscriptPrecompiledData& Context, asCObjectType* Type) const
{
	FAngelscriptScopeTotalTimer Timer(TIMER_ProcessProperties);

	auto* Module = (asCModule*)Type->GetModule();

	Type->derivedFrom = (asCObjectType*)Context.GetTypeInfo(DerivedFrom);
	Type->shadowType = Context.GetTypeInfo(ShadowType);

	if (Type->shadowType != nullptr && !(Type->flags & asOBJ_VALUE))
		Type->basePropertyOffset = ((asCObjectType*)Type->shadowType)->size;
	else
		Type->basePropertyOffset = 0;

	if (Type->derivedFrom != nullptr)
	{
		Context.ProcessProperties(Type->derivedFrom);
		Type->size = Type->derivedFrom->size;
		Type->alignment = Type->derivedFrom->alignment;
	}
	else if (Type->shadowType != nullptr)
	{
		Type->alignment = Type->shadowType->alignment;
		if (!(Type->flags & asOBJ_VALUE))
		{
			UClass* UnrealClass = (UClass*)Type->shadowType->GetUserData();
			check(UnrealClass != nullptr);
			Type->size = UnrealClass->GetStructureSize();
		}
		else
		{
			Type->size = 0;
		}
	}
	else
	{
		Type->size = 0;
		Type->alignment = 8;
	}

	int32 PropCount = Properties.Num();
	Type->properties.SetLength(0);
	Type->properties.AllocateNoConstruct(PropCount, 0);
	Type->localProperties.AllocateNoConstruct(PropCount, 0);
	Type->propertyTable.Reserve(PropCount);

	for (int32 i = 0; i < PropCount; ++i)
	{
		asCObjectProperty* Property = Properties[i].Create(Context);

		Type->localProperties.PushLast(Property);
		Type->properties.PushLast(Property);
		Type->propertyTable.Add(Property);

		if (auto* TypeInfo = Property->type.GetTypeInfo())
		{
			TypeInfo->AddRefInternal();
			if (Property->type.IsObject() && (Property->type.GetTypeInfo()->flags & asOBJ_VALUE) != 0)
				Context.ProcessProperties(TypeInfo);
		}

		Type->size = Align(Type->size, Property->type.GetAlignment());
		Type->alignment = FMath::Max(Type->alignment, Property->type.GetAlignment());
		Property->byteOffset = Type->size;

		if( Property->type.IsObject() )
		{
			if ((Property->type.GetTypeInfo()->flags & asOBJ_VALUE) != 0)
				Type->size += Property->type.GetSizeInMemoryBytes();
			else
				Type->size += Property->type.GetSizeOnStackDWords() * 4;
		}
		else if (Property->type.IsFuncdef())
		{
			Type->size += AS_PTR_SIZE*4;
		}
		else
		{
			Type->size += Property->type.GetSizeInMemoryBytes();
		}
	}

	// Align the size of the type with its base alignment
	Type->size = Align(Type->size, Type->alignment);
}

void FAngelscriptPrecompiledClass::CreateFunctions(FAngelscriptPrecompiledData& Context, asCObjectType* Type) const
{
	FAngelscriptScopeTotalTimer Timer(TIMER_CreateFunctions);

	auto* Module = (asCModule*)Type->GetModule();

	// Create all functions
	bool bIsStruct = (Type->flags & asOBJ_VALUE) != 0;
	if (!bIsStruct)
	{
		// Construct the virtual function table for this object type
		int32 MethodCount = MethodTable.Num();
		Type->virtualFunctionTable.SetLength(MethodCount);
		Type->methodTable.Reserve(MethodCount);

		for (int32 i = 0; i < MethodCount; ++i)
		{
			int32 Index = MethodTable[i];
			if (Index == -1)
			{
				Type->virtualFunctionTable[i] = nullptr;
			}
			else
			{
				auto* Function = Methods[Index].Create(Context, Module, true);

				Function->id = Context.Engine->GetNextScriptFunctionId();
				Module->AddScriptFunction(Function);

				Function->objectType = Type;
				Function->objectType->AddRefInternal();
				Function->vfTableIdx = i;

				Type->virtualFunctionTable[i] = Function;
				Function->AddRefInternal();

				// We need to make sure the function has a signature id before we do anything else
				Function->CalculateParameterOffsets();

				Type->methods.PushLast(Function->id);
				Function->AddRefInternal();

				Type->methodTable.Add(Function);
			}
		}
	}
	else
	{
		// Directly load struct functions into the methods list, since structs
		// don't have virtual function tables.
		int32 MethodCount = Methods.Num();
		Type->methods.SetLength(MethodCount);
		Type->methodTable.Reserve(MethodCount);

		for (int32 i = 0; i < MethodCount; ++i)
		{
			auto* Function = Methods[i].Create(Context, Module, true);

			Function->id = Context.Engine->GetNextScriptFunctionId();
			Module->AddScriptFunction(Function);
			Function->objectType = Type;
			Function->objectType->AddRefInternal();
			Function->CalculateParameterOffsets();

			Function->AddRefInternal();
			Type->methods[i] = Function->GetId();
			Type->methodTable.Add(Function);
		}
	}

	// Create constructors
	int32 ConstructorCount = Constructors.Num();
	for (int32 i = 0; i < ConstructorCount; ++i)
	{
		auto* Function = Constructors[i].Create(Context, Module, true);
		Function->objectType = Type;
		Function->objectType->AddRefInternal();

		Function->id = Context.Engine->GetNextScriptFunctionId();

		Function->CalculateParameterOffsets();
		Module->AddScriptFunction(Function);

		Function->AddRefInternal();
		Type->beh.constructors.PushLast(Function->GetId());
		Function->isInUse = true;
	}

	// Create factories
	int32 FactoryCount = FactoryRefs.Num();
                                                                                                       
    if (!FPreparedModuleCacheSet::IsApplying(&Context))
                                                                                                     
	for (int32 i = 0; i < FactoryCount; ++i)
		Type->beh.factories.PushLast(Context.GetFunctionId(FactoryRefs[i], true, true));

	// Create other behavior functions
	int32 BehaviorCount = BehaviorFunctions.Num();
	for (int32 i = 0; i < BehaviorCount; ++i)
	{
		auto* Function = BehaviorFunctions[i].Create(Context, Module, true);
		Function->objectType = Type;
		Function->objectType->AddRefInternal();
		Function->id = Context.Engine->GetNextScriptFunctionId();

		Function->CalculateParameterOffsets();
		Module->AddScriptFunction(Function);
		Function->AddRefInternal();
		Function->isInUse = true;

		int32 BehType = BehaviorFunctionTypes[i];
		if (BehType == asBEHAVE_DESTRUCT)
		{
			Type->beh.destruct = Function->GetId();
		}
		else
		{
			check(false);
		}
	}
}

void FAngelscriptPrecompiledClass::PreProcessFunctions(FAngelscriptPrecompiledData& Context, asCObjectType* Type) const
{
	FAngelscriptScopeTotalTimer Timer(TIMER_PreProcessFunctions);

	auto* Module = (asCModule*)Type->GetModule();
	bFunctionsPreProcessed = true;

	int32 PotentialMethods = Type->methods.GetLength();
	int32 PotentialProperties = Type->properties.GetLength();
	if (Type->derivedFrom != nullptr)
	{
		int32 DerivedProperties = ((asCObjectType*)Type->derivedFrom)->properties.GetLength();;
		PotentialProperties += DerivedProperties;

		// Make sure functions are preprocessed on the derived type first
                                                                                                                       
				const FAngelscriptPrecompiledClass* const* DerivedData = Context.ClassesLoadedFromPrecompiledData->Find(Type->derivedFrom);
                                                                                                                     
		if (DerivedData != nullptr && !(*DerivedData)->bFunctionsPreProcessed)
			                                                                                                       
            (*DerivedData)->PreProcessFunctions(FPreparedModuleCacheSet::ContextForType(Context, Type->derivedFrom), Type->derivedFrom);
                                                                                                     
	}

	Type->properties.AllocateNoConstruct(PotentialProperties, true);
	Type->methods.AllocateNoConstruct(PotentialMethods, true);
	Type->methodTable.Reserve(PotentialMethods);
	Type->propertyTable.Reserve(PotentialProperties);

	// Init properties from baseclass
	{
		FAngelscriptScopeTotalTimer SubTimer(TIMER_AppendProperties);

		if (Type->derivedFrom != nullptr)
		{
			auto& properties = ((asCObjectType*)Type->derivedFrom)->properties;
			int32 ShadowOffset = Type->basePropertyOffset;
			for (int32 i = 0, Count = properties.GetLength(); i < Count; ++i)
			{
				asCObjectProperty* Property = properties[i];
				if (Property->byteOffset < ShadowOffset)
					continue;

				Type->properties.PushLast(Property);
				Type->propertyTable.Add(Property);
			}
		}
	}

	// Fill out the missing entries in the virtual function table with the parent class' function
	bool bIsStruct = (Type->flags & asOBJ_VALUE) != 0;
	if (!bIsStruct)
	{
		FAngelscriptScopeTotalTimer SubTimer(TIMER_VirtualTableLookup);

		int32 MethodCount = Type->virtualFunctionTable.GetLength();
		for (int32 i = 0; i < MethodCount; ++i)
		{
			auto* RealFunction = Type->virtualFunctionTable[i];
			if (RealFunction == nullptr)
			{
				// Look up the parent's real function in this slot to place in the vftable
				auto* CheckType = Type->derivedFrom;
				while (CheckType != nullptr)
				{
					if (CheckType->virtualFunctionTable[i] != nullptr)
					{
						RealFunction = CheckType->virtualFunctionTable[i];
						break;
					}
					CheckType = CheckType->derivedFrom;
				}

				Type->virtualFunctionTable[i] = RealFunction;
				RealFunction->AddRefInternal();
				Type->methods.PushLast(RealFunction->id);
				RealFunction->AddRefInternal();
				Type->methodTable.Add(RealFunction);
			}
		}
	}
}

void FAngelscriptPrecompiledClass::ProcessFunctions(FAngelscriptPrecompiledData& Context, asCObjectType* Type) const
{
	FAngelscriptScopeTotalTimer Timer(TIMER_ProcessFunctions);

	// Fill out behavior functions
	int32 BehIndex = 0;
	auto& beh = Type->beh;
	beh.factory = Context.GetFunctionId(BehaviorRefs[BehIndex++]);
	beh.listFactory = Context.GetFunctionId(BehaviorRefs[BehIndex++]);
	beh.copyfactory = Context.GetFunctionId(BehaviorRefs[BehIndex++]);
	beh.construct = Context.GetFunctionId(BehaviorRefs[BehIndex++]);
	beh.copyconstruct = Context.GetFunctionId(BehaviorRefs[BehIndex++]);
	beh.destruct = Context.GetFunctionId(BehaviorRefs[BehIndex++]);
	beh.copy = Context.GetFunctionId(BehaviorRefs[BehIndex++]);
                                                                                                       
    if (FPreparedModuleCacheSet::IsApplying(&Context))
    {
        // These slots own refs independently of the factory/constructor arrays.
        // DestroyInternal releases them even when the target is a VM builtin.
        if (beh.copy) Context.Engine->scriptFunctions[beh.copy]->AddRefInternal();
        if (beh.listFactory) Context.Engine->scriptFunctions[beh.listFactory]->AddRefInternal();
    }
                                                                                                     

	// Process functions
	bool bIsStruct = (Type->flags & asOBJ_VALUE) != 0;
	if (!bIsStruct)
	{
		int32 MethodCount = MethodTable.Num();
		for (int32 i = 0; i < MethodCount; ++i)
		{
			int32 Index = MethodTable[i];
			if (Index == -1)
				continue;

			auto* Function = Type->virtualFunctionTable[i];
			Methods[Index].Process(Context, Function);
		}
	}
	else
	{
		int32 MethodCount = Methods.Num();
		for (int32 i = 0; i < MethodCount; ++i)
		{
			auto* Function = Context.Engine->GetScriptFunction(Type->methods[i]);
			Methods[i].Process(Context, Function);
		}
	}

	// Process constructors
	int32 ConstructorCount = Constructors.Num();
	for (int32 i = 0; i < ConstructorCount; ++i)
	{
		auto* Function = Context.Engine->GetScriptFunction(beh.constructors[i]);
		Constructors[i].Process(Context, Function);
	}

	// Process other behaviors
	int32 BehaviorCount = BehaviorFunctions.Num();
	for (int32 i = 0; i < BehaviorCount; ++i)
	{
		int32 BehType = BehaviorFunctionTypes[i];
		if (BehType == asBEHAVE_DESTRUCT)
		{
			auto* Function = Context.Engine->GetScriptFunction(beh.destruct);
			BehaviorFunctions[i].Process(Context, Function);
		}
		else
		{
			check(false);
		}
	}

#if DO_CHECK
	check(IsAligned(Type->size, Type->alignment));
	if (Type->derivedFrom != nullptr)
		check(Type->size >= Type->derivedFrom->size);
	if (Type->shadowType != nullptr)
		check(Type->size >= (int)Type->shadowType->GetSize());

	int32 PropCount = Type->properties.GetLength();
	for (int32 i = 0; i < PropCount; ++i)
	{
		asCObjectProperty* Property = Type->properties[i];
		check(Property->byteOffset <= Type->size);
		check(IsAligned(Property->byteOffset, Property->type.GetAlignment()));

		int32 PropSize = 0;
		if( Property->type.IsObject() )
		{
			if( (Property->type.GetTypeInfo()->flags & asOBJ_VALUE) != 0 )
				PropSize = Property->type.GetSizeInMemoryBytes();
			else
				PropSize = Property->type.GetSizeOnStackDWords()*4;
		}
		else if (Property->type.IsFuncdef())
			PropSize = AS_PTR_SIZE*4;
		else
			PropSize = Property->type.GetSizeInMemoryBytes();

		check(Property->byteOffset + PropSize <= Type->size);
	}
#endif
}

void FAngelscriptPrecompiledEnum::InitFrom(FAngelscriptPrecompiledData& Context, asCModule* Module, asCEnumType* Type)
{
	Name = Type->GetName();
	Namespace = Type->GetNamespace();

	int32 ValueCount = Type->enumValues.GetLength();
	EnumNames.SetNum(ValueCount);
	EnumValues.SetNum(ValueCount);
	for (int32 i = 0; i < ValueCount; ++i)
	{
		EnumNames[i] = Type->enumValues[i]->name.AddressOf();
		EnumValues[i] = Type->enumValues[i]->value;
	}
}

asCEnumType* FAngelscriptPrecompiledEnum::Create(FAngelscriptPrecompiledData& Context, asCModule* Module) const
{
                                                                                                       
	asCEnumType* Type;
	if (GScopedScriptPreallocatedMemStack == nullptr && !FPreparedModuleCacheSet::IsApplying(&Context))
	{
                                                                                                        
                                                                                                                      
#if UE_VERSION_OLDER_THAN(5, 6, 0)
		int Index = EnumTypeArena.Add(1);
		Type = EnumTypeArena[Index].GetTypedPtr();
#else
		int Index = EnumTypeArena.Emplace();
		Type = &EnumTypeArena[Index].GetUnchecked();
#endif
// SOLOAS-COMPAT-END
                                                                                                      
		new(Type) asCEnumType(Context.Engine);
	}
	else
	{
		Type = asNEW(asCEnumType)(Context.Engine);
	}
                                                                                                     

	Type->name = *Name;
	Type->flags = asOBJ_ENUM;
	Type->size = 1;
	Type->alignment = 1;

	Type->module = Module;
	Type->nameSpace = Context.GetNamespace(Namespace);

	Module->enumTypes.PushLast(Type);
	Module->allLocalTypes.Add(Type);

	int32 ValueCount = EnumNames.Num();
	Type->enumValues.SetLength(ValueCount);
	for (int32 i = 0; i < ValueCount; ++i)
	{
		Type->enumValues[i] = asNEW(asSEnumValue)();
		Type->enumValues[i]->name = *EnumNames[i];
		Type->enumValues[i]->value = EnumValues[i];
	}

	return Type;
}

void FAngelscriptPrecompiledGlobalVariable::InitFrom(FAngelscriptPrecompiledData& Context, asCModule* Module, asCGlobalProperty* Property)
{
	Name = Property->name.AddressOf();
	Namespace = Property->nameSpace->name.AddressOf();

	Type.InitFrom(Context, Property->type);

	if (Property->isPureConstant)
	{
		bIsPureConstant = true;
		PureConstantValue = (uint64)Property->storage;
	}
	else if (Property->isDefaultInit)
	{
		bIsDefaultInit = true;
	}
	else
	{
		if (Property->initFunc != nullptr)
		{
			bHasInitFunction = true;
			InitFunc.InitFrom(Context, Module, Property->initFunc);

			// Init functions should never be in the module itself, they are managed by the property
			check(Module->scriptFunctions.IndexOf(Property->initFunc) == -1);
		}
		else
		{
			bHasInitFunction = false;
		}
	}
}

asCGlobalProperty* FAngelscriptPrecompiledGlobalVariable::Create(FAngelscriptPrecompiledData& Context, asCModule* Module) const
{
	asCDataType DataType;
	Type.Create(Context, DataType);
	Context.ProcessProperties(DataType.GetTypeInfo());

                                                                                                       
	asCGlobalProperty* Property;
	if (GScopedScriptPreallocatedMemStack == nullptr && !FPreparedModuleCacheSet::IsApplying(&Context))
	{
                                                                                                              
                                                                                                                      
#if UE_VERSION_OLDER_THAN(5, 6, 0)
		int Index = GlobalPropertyArena.Add(1);
		Property = GlobalPropertyArena[Index].GetTypedPtr();
#else
		int Index = GlobalPropertyArena.Emplace();
		Property = &GlobalPropertyArena[Index].GetUnchecked();
#endif
// SOLOAS-COMPAT-END
                                                                                                            
		new(Property) asCGlobalProperty();
	}
	else
	{
		Property = asNEW(asCGlobalProperty)();
	}
                                                                                                     

	Property->name = *Name;
	Property->nameSpace = Context.GetNamespace(Namespace);
	Property->module = Module;
	Property->type = DataType;
	Property->AllocateMemory();
	Property->id = (asUINT)-1;

	Module->engine->varAddressMap.Add(Property->GetAddressOfValue(), Property);
	Module->scriptGlobals.Add(Property);
	Module->scriptGlobalsList.PushLast(Property);
	Property->AddRef();

	if (bIsPureConstant)
	{
		Property->isPureConstant = true;
		Property->storage = (asQWORD)PureConstantValue;
	}
	else if (bIsDefaultInit)
	{
		Property->isDefaultInit = true;
	}
	else if (bHasInitFunction)
	{
		asCScriptFunction* Function = InitFunc.Create(Context, Module, false);

		Function->id = Context.Engine->GetNextScriptFunctionId();
		Function->CalculateParameterOffsets();

		Context.Engine->AddScriptFunction(Function);
                                                                                                            
		// The global property retains the init function until normal engine teardown.
                                                                                                          

		Property->SetInitFunc(Function);
	}

	return Property;
}

void FAngelscriptPrecompiledGlobalVariable::Process(FAngelscriptPrecompiledData& Context, asCModule* Module, asCGlobalProperty* Property) const
{
	if (Property->initFunc != nullptr)
	{
		check(bHasInitFunction);
		InitFunc.Process(Context, Property->initFunc);
	}
}

void FAngelscriptPrecompiledModule::InitFrom(FAngelscriptPrecompiledData& Context, asCModule* Module)
{
	ModuleName = Module->GetName();
                                                                                                                        
	for (const auto& DependencyPair : Module->moduleDependencies)
	{
		if (DependencyPair.Key != nullptr && DependencyPair.Key != Module)
			Dependencies.AddUnique(ANSI_TO_TCHAR(DependencyPair.Key->GetName()));
	}
                                                                                                                      
	for (FString& InitFunction : Context.ModuleDesc->PostInitFunctions)
		PostInitFunctions.Add(InitFunction);

	TSharedPtr<FAngelscriptClassDesc> StaticsClass;
	for (auto ClassDescInModule : Context.ModuleDesc->Classes)
	{
		if (ClassDescInModule->bIsStaticsClass)
		{
			StaticsClass = ClassDescInModule;
			break;
		}
	}

	if (StaticsClass.IsValid())
		StaticsClassName = StaticsClass->ClassName;
	else
		StaticsClassName.Empty();

	for (int i = 0, Count = Module->scriptFunctions.GetLength(); i < Count; ++i)
	{
		asCScriptFunction* Function = Module->scriptFunctions[i];

		// Functions inside classes are handled by the class
		if (Function->objectType != nullptr)
			continue;

		if (StaticsClass.IsValid())
			Context.FunctionDesc = StaticsClass->GetMethodByScriptName(ANSI_TO_TCHAR(Function->GetName()));
		else
			Context.FunctionDesc = nullptr;

		Functions.Emplace_GetRef().InitFrom(Context, Module, Function);
	}

	Context.FunctionDesc = nullptr;

	for (int i = 0, Count = Module->classTypes.GetLength(); i < Count; ++i)
	{
		Context.ClassDesc = Context.ModuleDesc->GetClass(Module->classTypes[i]);
		Classes.Emplace_GetRef().InitFrom(Context, Module, Module->classTypes[i]);
	}

	for (int i = 0, Count = Module->enumTypes.GetLength(); i < Count; ++i)
		Enums.Emplace_GetRef().InitFrom(Context, Module, Module->enumTypes[i]);

	Module->scriptGlobals.IterateAll([&](asCGlobalProperty* Prop)
	{
		GlobalVariables.Emplace_GetRef().InitFrom(Context, Module, Prop);
	});

	for (auto DelegateDesc : Context.ModuleDesc->Delegates)
	{
		if (DelegateDesc->bIsMulticast)
			DeclaredEvents.Add(DelegateDesc->DelegateName);
		else
			DeclaredDelegates.Add(DelegateDesc->DelegateName);
	}

	if (Context.ModuleDesc->Code.Num() != 0)
		ScriptRelativeFilename = Context.ModuleDesc->Code[0].RelativeFilename;
}

int32 FAngelscriptPrecompiledData::GetScriptSection()
{
	if (ScriptSectionIdx != -1)
		return ScriptSectionIdx;
	check(ScriptRelativeFilename != nullptr);

	FString ScriptFile = FAngelscriptManager::GetScriptRootDirectory() / *ScriptRelativeFilename->UnrealString();
	ScriptSectionIdx = Engine->GetScriptSectionNameIndex(TCHAR_TO_ANSI(*ScriptFile));
	return ScriptSectionIdx;
}

void FAngelscriptPrecompiledData::ProcessProperties(asITypeInfo* TypeInfo)
{
	if (TypeInfo == nullptr)
		return;

	int32 Flags = ((asCTypeInfo*)TypeInfo)->flags;

	// Some template instances resize based on their subtype
	if ((Flags & asOBJ_TEMPLATE_SUBTYPE_DETERMINES_SIZE) != 0)
	{
		auto* ObjectType = (asCObjectType*)TypeInfo;
		if (auto* SubType = ObjectType->templateSubTypes[0].GetTypeInfo())
		{
			if ((SubType->flags & asOBJ_REF) == 0)
				ProcessProperties(SubType);
		}
		ObjectType->CalculateTemplateSize();
		return;
	}

	// C++ Objects don't need to process properties
	if ((Flags & asOBJ_SCRIPT_OBJECT) == 0)
		return;

	// If size is not -1 we've already processed it
	auto* ObjectType = (asCObjectType*)TypeInfo;
	if (ObjectType->size != -1)
		return;

                                                                                                                
		const FAngelscriptPrecompiledClass& PrecompiledClass = *ClassesLoadedFromPrecompiledData->FindChecked(TypeInfo);
                                                                                                              
                                                                                                       
    PrecompiledClass.ProcessProperties(FPreparedModuleCacheSet::ContextForType(*this, TypeInfo), ObjectType);
                                                                                                     

	// If it's not in our current module's list of classes to process, that
	// means our dependency ordering has already processed it for us.
}



void FAngelscriptPrecompiledModule::ApplyToModule_Stage1(FAngelscriptPrecompiledData& Context, asIScriptModule* InModule) const
{
	asCModule* Module = (asCModule*)InModule;

	Context.Engine->deferValidationOfTemplateTypes = true;
	Context.Engine->deferCalculatingTemplateSize = true;
	Context.ScriptRelativeFilename = &ScriptRelativeFilename;
	Context.ScriptSectionIdx = -1;

	// Create classes for this module
	for (int32 i = 0, Count = Classes.Num(); i < Count; ++i)
	{
		asCObjectType* Type = Classes[i].Create(Context, Module);
		ClassTypes.Add(Type);
                                                                                                                 
				Context.ClassesLoadedFromPrecompiledData->Add(Type, &Classes[i]);
                                                                                                               
	}

	// Delegates and events should be tagged before we use them
	for (const FStringInArchive& Event : DeclaredEvents)
	{
		auto* ObjectType = CastToObjectType(Module->allLocalTypes.FindFirst(*Event));
		if (ObjectType != nullptr)
			ObjectType->plainUserData = (asPWORD)FAngelscriptType::TAG_UserData_Multicast_Delegate;
	}

	for (const FStringInArchive& Event : DeclaredDelegates)
	{
		auto* ObjectType = CastToObjectType(Module->allLocalTypes.FindFirst(*Event));
		if (ObjectType != nullptr)
			ObjectType->plainUserData = (asPWORD)FAngelscriptType::TAG_UserData_Delegate;
	}

	// Create enum types
	for (const FAngelscriptPrecompiledEnum& Enum : Enums)
		Enum.Create(Context, Module);
}

void FAngelscriptPrecompiledModule::ApplyToModule_Stage2(FAngelscriptPrecompiledData& Context, asIScriptModule* InModule) const
{
	asCModule* Module = (asCModule*)InModule;
	Context.ScriptRelativeFilename = &ScriptRelativeFilename;
	Context.ScriptSectionIdx = -1;

	// Process properties for all classes we created
	for (int32 i = 0, Count = Classes.Num(); i < Count; ++i)
		Classes[i].ProcessProperties(Context, ClassTypes[i]);

	// Allocate global variables
	GlobalProperties.SetNum(GlobalVariables.Num());
	for (int32 i = 0, Count = GlobalVariables.Num(); i < Count; ++i)
		GlobalProperties[i] = GlobalVariables[i].Create(Context, Module);

	// Create global functions
	GlobalFunctions.SetNum(Functions.Num());
	for (int32 i = 0, Count = Functions.Num(); i < Count; ++i)
	{
		asCScriptFunction* Function = Functions[i].Create(Context, Module, true);
		Function->id = Context.Engine->GetNextScriptFunctionId();
		Function->CalculateParameterOffsets();
		Module->AddScriptFunction(Function);

		GlobalFunctions[i] = Function;
		Module->globalFunctions.Add(Function);
		Module->globalFunctionList.PushLast(Function);
	}

	// Create function objects for each class
	for (int32 i = 0, Count = Classes.Num(); i < Count; ++i)
		Classes[i].CreateFunctions(Context, ClassTypes[i]);
}

void FAngelscriptPrecompiledModule::ApplyToModule_Stage3(FAngelscriptPrecompiledData& Context, asIScriptModule* InModule) const
{
	asCModule* Module = (asCModule*)InModule;
	Context.ScriptRelativeFilename = &ScriptRelativeFilename;
	Context.ScriptSectionIdx = -1;

	// Do pre-processing on all classes
	for (int32 i = 0, Count = Classes.Num(); i < Count; ++i)
		Classes[i].PreProcessFunctions(Context, ClassTypes[i]);

	// Process data for global functions
	for (int32 i = 0, Count = Functions.Num(); i < Count; ++i)
		Functions[i].Process(Context, GlobalFunctions[i]);

	// Do post-processing on all classes
	for (int32 i = 0, Count = Classes.Num(); i < Count; ++i)
		Classes[i].ProcessFunctions(Context, ClassTypes[i]);

	// Do post-processing on global properties
	for (int32 i = 0, Count = GlobalVariables.Num(); i < Count; ++i)
		GlobalVariables[i].Process(Context, Module, GlobalProperties[i]);

	// Trigger steps normally performed by a call to Build()
	Module->JITCompile();
                                                                                                       
    if (FPreparedModuleCacheSet::IsApplying(&Context))
        for (auto* Type : ClassTypes) AngelscriptStructLiveValues::TypeCompiled(Type);
                                                                                                     
                                                                                                                   
	}
                                                                                                                 

asSNameSpace* FAngelscriptPrecompiledData::GetNamespace(const FStringInArchive& Namespace)
{
	FAngelscriptScopeTotalTimer Timer(TIMER_GetNamespace);
                                                                                                       
    if (Namespace.Len() == 0 && FPreparedModuleCacheSet::IsApplying(this)) return Engine->nameSpaces[0];
                                                                                                     
	if (Namespace.Len() != 0)
		return Engine->AddNameSpace(*Namespace);
	else
		return Engine->defaultNamespace;
}

FAngelscriptPrecompiledReference FAngelscriptPrecompiledData::ReferenceTypeInfo(asITypeInfo* TypeInfo)
{
	if (TypeInfo == nullptr)
		return FAngelscriptPrecompiledReference{ 0 };

	int64 Pointer = (int64)(SIZE_T)TypeInfo;
	if (!TypeReferences.Contains(Pointer))
	{
		FAngelscriptTypeReference Ref;
		Ref.Name = TypeInfo->GetName();

		if ((TypeInfo->GetFlags() & asOBJ_TEMPLATE_SUBTYPE) == 0)
		{
			// Regular types are stored by name and subtypes
			Ref.Namespace = TypeInfo->GetNamespace();

			if (asCModule* Module = (asCModule*)TypeInfo->GetModule())
				Ref.Module = Module->GetName();

			int32 SubTypeCount = TypeInfo->GetSubTypeCount();
			if (SubTypeCount > 0)
			{
				auto* ObjType = (asCObjectType*)TypeInfo;
				if (ObjType->templateBaseType != nullptr)
				{
					Ref.SubTypes.SetNum(SubTypeCount);
					for (int32 i = 0; i < SubTypeCount; ++i)
						Ref.SubTypes[i].InitFrom(*this, ObjType->templateSubTypes[i]);
				}
			}
		}
		else
		{
			// Template generic subtypes are stored specially
			Ref.Module = TEXT("$__T__");

			// Find the template type this is part of
			bool bFoundSubType = false;
			for (int32 i = 0, Count = Engine->registeredTemplateTypes.GetLength(); i < Count; ++i)
			{
				auto* TemplType = Engine->registeredTemplateTypes[i];

				for (int32 j = 0, SubCount = TemplType->templateSubTypes.GetLength(); j < SubCount; ++j)
				{
					auto* SubType = TemplType->templateSubTypes[j].GetTypeInfo();
					if (SubType == TypeInfo)
					{
						Ref.Namespace = TemplType->GetName();
						bFoundSubType = true;
						break;
					}
				}

				if (bFoundSubType)
					break;
			}
		}


		TypeReferences.Add(Pointer, Ref);
		TypeIdReferenceToPointer.Add(TypeInfo->GetTypeId(), Pointer);
	}

	return FAngelscriptPrecompiledReference{ (int64)(SIZE_T)TypeInfo };
}

                                                                                                                     
static asCModule* FindModuleForPrecompiledReference(asCScriptEngine* Engine, const FStringInArchive& ReferenceModule)
{
	const FString ReferencedModuleName = ReferenceModule.UnrealString();
	asCModule* ExactModule = (asCModule*)Engine->GetModule(*ReferenceModule, false);
	asCModule* CompilingModule = nullptr;
	for (asUINT Index = 0; Index < Engine->scriptModules.GetLength(); ++Index)
	{
		asCModule* Candidate = Engine->scriptModules[Index];
		if (Candidate == nullptr)
			continue;

		const FString CandidateName = ANSI_TO_TCHAR(Candidate->GetName());
		if (CandidateName == ReferencedModuleName)
			continue;

		FString CandidateBaseName = CandidateName;
		const ANSICHAR* BaseModuleName = Candidate->GetBaseModuleName().AddressOf();
		if (BaseModuleName != nullptr && BaseModuleName[0] != '\0')
			CandidateBaseName = ANSI_TO_TCHAR(BaseModuleName);

		if (CandidateBaseName == ReferencedModuleName)
		{
			CompilingModule = Candidate;
		}
	}
	return CompilingModule != nullptr ? CompilingModule : ExactModule;
}

                                                                                                                   
asCTypeInfo* FAngelscriptPrecompiledData::GetTypeInfo(const FAngelscriptPrecompiledReference& Reference, bool bAddRef)
{
	if (Reference.OldReference == 0)
		return nullptr;

	// Check if it's in the cache
	void** TypeInfoPtr = CachedPointerReferences.Find(Reference.OldReference);
	if (TypeInfoPtr != nullptr)
	{
		if (bAddRef)
			((asCTypeInfo*)*TypeInfoPtr)->AddRefInternal();
		return (asCTypeInfo*)*TypeInfoPtr;
	}

	FAngelscriptScopeTotalTimer Timer(TIMER_TypeInfoLookup);

	// Do the reference lookup
	FAngelscriptTypeReference* RefPtr;
	
	{
		FAngelscriptScopeTotalTimer SubTimer(TIMER_TypeReferenceFind);
		RefPtr = TypeReferences.Find(Reference.OldReference);
		if (RefPtr == nullptr)
		{
			check(!FunctionReferences.Contains(Reference.OldReference));
			check(!GlobalReferences.Contains(Reference.OldReference));
		}
		checkf(RefPtr != nullptr, TEXT("Loaded an angelscript type reference that wasn't saved properly!"));
	}

	FAngelscriptTypeReference& Ref = *RefPtr;

	asCTypeInfo* FoundType = nullptr;
	asSNameSpace* ns = GetNamespace(Ref.Namespace);

	if (Ref.Namespace.Len() != 0 && Ref.Module == "$__T__")
	{
		FAngelscriptScopeTotalTimer SubTimer(TIMER_FindTemplateSubType);

		// This is a special case that refers to a genericized template subtype
		auto* BaseType = (asCObjectType*)Engine->GetTypeInfo(*Ref.Namespace, Engine->defaultNamespace);
		for (int32 i = 0, Count = BaseType->templateSubTypes.GetLength(); i < Count; ++i)
		{
			auto* SubType = BaseType->templateSubTypes[i].GetTypeInfo();
			if (SubType->name == *Ref.Name)
			{
				FoundType = SubType;
				break;
			}
		}
	}
	else if (Ref.Module.Len() != 0 && Ref.SubTypes.Num() == 0)
	{
		// If a module is specified this is a script type
                                                                                                                    
		asCModule* Module = nullptr;
                                                                                                                  
		{
			FAngelscriptScopeTotalTimer SubTimer(TIMER_FindModuleForType);
                                                                                                                   
			Module = FindModuleForPrecompiledReference(Engine, Ref.Module);
                                                                                                                 
		}
		if (Module != nullptr)
		{
			FAngelscriptScopeTotalTimer SubTimer(TIMER_FindTypeInModule);
			FoundType = Module->GetType(*Ref.Name, ns);
		}

		checkf(Module != nullptr,
			TEXT("Module '%s' for angelscript reference to type '%s' could not be found"),
			ANSI_TO_TCHAR(*Ref.Module), ANSI_TO_TCHAR(*Ref.Name));
		checkf(FoundType != nullptr,
			TEXT("Angelscript reference to type '%s' in module '%s' could not be found"),
			ANSI_TO_TCHAR(*Ref.Name), ANSI_TO_TCHAR(*Ref.Module));
	}
	else
	{
		// No module, so this is an engine type
		{
			FAngelscriptScopeTotalTimer SubTimer(TIMER_FindTypeInEngine);
			FoundType = (asCTypeInfo*)Engine->GetTypeInfo(*Ref.Name, ns);
		}

		// The two default behavior types have hardcoded special names
		if (FoundType == nullptr)
		{
			FAngelscriptScopeTotalTimer SubTimer(TIMER_FindHardcodedType);
			if (Ref.Name == "$obj")
				FoundType = &Engine->scriptTypeBehaviours;
			else if (Ref.Name == "$func")
				FoundType = &Engine->functionBehaviours;
		}
	}

	if (FoundType == nullptr)
	{
		checkf(FoundType != nullptr,
			TEXT("Angelscript reference to type '%s' in module '%s' could not be found"),
			ANSI_TO_TCHAR(*Ref.Name), ANSI_TO_TCHAR(*Ref.Module));
		return nullptr;
	}

	// If it's a template type we need to make sure it's instantiated
	if (Ref.SubTypes.Num() != 0)
	{
		FAngelscriptScopeTotalTimer SubTimer(TIMER_FindTemplateInstance);

		asCArray<asCDataType> subTypes;
		subTypes.SetLength(Ref.SubTypes.Num());
		for (int32 i = 0, Count = Ref.SubTypes.Num(); i < Count; ++i)
			Ref.SubTypes[i].Create(*this, subTypes[i]);

		asCObjectType* TemplInst = Engine->GetTemplateInstanceType((asCObjectType*)FoundType, subTypes, nullptr);

		// Keep and leak an external reference to the template type.
		// We're never going to delete this anyway in this case, and assigning
		// it to the appropriate module would be a pain.
		TemplInst->AddRef();
		FoundType = TemplInst;
	}

	if (bAddRef)
		FoundType->AddRefInternal();

	{
		FAngelscriptScopeTotalTimer SubTimer(TIMER_UpdateReferenceMap);
		CachedPointerReferences.Add(Reference.OldReference, FoundType);
	}

	// Make sure we can access typeid on this pointer
	if (FoundType != nullptr)
		FoundType->GetTypeId();

	return FoundType;
}

FAngelscriptPrecompiledReference FAngelscriptPrecompiledData::ReferenceTypeId(int TypeId)
{
	if (TypeId == 0)
		return FAngelscriptPrecompiledReference{ 0 };
	if (TypeId <= asTYPEID_LAST_PRIMITIVE)
		return FAngelscriptPrecompiledReference{ TypeId };

	asITypeInfo* TypeInfo = Engine->GetTypeInfoById(TypeId);
	ReferenceTypeInfo(TypeInfo);

	check((TypeId & (asTYPEID_MASK_SEQNBR | asTYPEID_MASK_OBJECT)) == TypeInfo->GetTypeId());
	return FAngelscriptPrecompiledReference{ (int64)TypeId };
}

int FAngelscriptPrecompiledData::GetTypeId(const FAngelscriptPrecompiledReference& Reference, bool bAddRef)
{
	if (Reference.OldReference == 0)
		return 0;
	if (Reference.OldReference <= asTYPEID_LAST_PRIMITIVE)
		return (int)Reference.OldReference;

	asDWORD Flags = ((asDWORD)Reference.OldReference) & ~(asTYPEID_MASK_SEQNBR | asTYPEID_MASK_OBJECT);
	int32 TypeInfoId = ((int32)Reference.OldReference) & (asTYPEID_MASK_SEQNBR | asTYPEID_MASK_OBJECT);

	int64* FoundPointer = TypeIdReferenceToPointer.Find(TypeInfoId);
	checkf(FoundPointer != nullptr, TEXT("Loaded an angelscript type id that wasn't saved properly!"));

	asCTypeInfo* TypeInfo = GetTypeInfo(FAngelscriptPrecompiledReference{ *FoundPointer }, bAddRef);
	check(TypeInfo->GetTypeId() != 0);
	return TypeInfo->GetTypeId() | Flags;
}

FAngelscriptPrecompiledReference FAngelscriptPrecompiledData::ReferenceFunction(asIScriptFunction* InFunction)
{
	if (InFunction == nullptr)
		return FAngelscriptPrecompiledReference{ 0 };

	int64 Pointer = (int64)(SIZE_T)InFunction;
	if (!FunctionReferences.Contains(Pointer))
	{
		asCScriptFunction* Function = (asCScriptFunction*)(InFunction);

		FAngelscriptFunctionReference Ref;

		Ref.Name = Function->name.AddressOf();
		Ref.Namespace = Function->GetNamespace();

		if (asCModule* Module = Function->module)
			Ref.Module = Module->GetName();

		int32 ParamCount = Function->parameterTypes.GetLength();
		Ref.ParameterTypes.SetNum(ParamCount);
		for (int32 i = 0; i < ParamCount; ++i)
			Ref.ParameterTypes[i].InitFrom(*this, Function->parameterTypes[i]);

		if (asCObjectType* objectType = Function->objectType)
		{
			Ref.bIsConst = Function->IsReadOnly();
			Ref.bIsMethod = true;
			Ref.ObjectType = ReferenceTypeInfo(objectType);
		}
		else if (Ref.Name == "$beh3" || Ref.Name == "$fact")
		{
			// Factories need to be read from the object type's factory list,
			// but the object type is only located in the return value
			Ref.ObjectType = ReferenceTypeInfo(Function->returnType.GetTypeInfo());
			Ref.bIsMethod = true;
			Ref.bIsConst = false;

			check(((asCObjectType*)Function->returnType.GetTypeInfo())->beh.factories.IndexOf(Function->GetId()) != -1);
		}

		Ref.ReturnType.InitFrom(*this, Function->returnType);

		FunctionReferences.Add(Pointer, Ref);
		FunctionIdReferenceToPointer.Add(Function->GetId(), Pointer);
	}

	return FAngelscriptPrecompiledReference{ Pointer };
}

bool FAngelscriptFunctionReference::MatchesSignature(FAngelscriptPrecompiledData& Context, asCScriptFunction* Function) const
{
	if (Function->IsReadOnly() != bIsConst)
		return false;

	int32 ParamCount = ParameterTypes.Num();
	if (Function->parameterTypes.GetLength() != ParamCount)
		return false;

	asCDataType ReturnDataType;
	ReturnType.Create(Context, ReturnDataType);

	if (Function->returnType != ReturnDataType)
		return false;

	for (int32 i = 0; i < ParamCount; ++i)
	{
		asCDataType ParamDataType;
		ParameterTypes[i].Create(Context, ParamDataType);

		if (ParamDataType != Function->parameterTypes[i])
			return false;
	}

	return true;
}

asCScriptFunction* FAngelscriptPrecompiledData::GetFunction(const FAngelscriptPrecompiledReference& Reference, bool bAddRef, bool bMarkInUse)
{
	if (Reference.OldReference == 0)
		return nullptr;

	// Check if it's in the cache
	void** FunctionPtr = CachedPointerReferences.Find(Reference.OldReference);
	if (FunctionPtr != nullptr)
	{
		if (bAddRef)
			((asCScriptFunction*)*FunctionPtr)->AddRefInternal();
		if (bMarkInUse)
			((asCScriptFunction*)*FunctionPtr)->isInUse = true;
		return (asCScriptFunction*)*FunctionPtr;
	}

	FAngelscriptScopeTotalTimer Timer(TIMER_FunctionLookup);

	// Do the reference lookup
	FAngelscriptFunctionReference* RefPtr = FunctionReferences.Find(Reference.OldReference);
	checkf(RefPtr != nullptr, TEXT("Loaded an angelscript type reference that wasn't saved properly!"));

	FAngelscriptFunctionReference& Ref = *RefPtr;
	asCScriptFunction* FoundFunction = nullptr;

	if (Ref.bIsMethod)
	{
		// Look up the function from the object type
		asCObjectType* Type = (asCObjectType*)GetTypeInfo(Ref.ObjectType, false);

		// Type must be preprocessed before we can load anything on it
		if (Type->flags & asOBJ_SCRIPT_OBJECT)
		{
			// Make sure functions are preprocessed on the derived type first
                                                                                                                        
				const FAngelscriptPrecompiledClass* const* DerivedData = ClassesLoadedFromPrecompiledData->Find(Type->derivedFrom);
                                                                                                                      
			if (DerivedData != nullptr && !(*DerivedData)->bFunctionsPreProcessed)
				                                                                                                       
            (*DerivedData)->PreProcessFunctions(FPreparedModuleCacheSet::ContextForType(*this, Type->derivedFrom), Type->derivedFrom);
                                                                                                     
		}

		// We might need to instantiate the template method
		if ((Type->flags & asOBJ_TEMPLATE) != 0)
		{
			TArray<asCScriptFunction*, TInlineAllocator<8>> TemplateMethods;
			Type->FindMethodUntil(*Ref.Name, [&](asCScriptFunction* CheckFunc)
			{
				if (!CheckFunc->traits.GetTrait(asTRAIT_GENERIC_TEMPLATE_FUNCTION))
				{
					if (Ref.MatchesSignature(*this, CheckFunc))
					{
						FoundFunction = CheckFunc;
						TemplateMethods.Reset();
						return true;
					}
					else
					{
						return false;
					}
				}
				else
				{
					TemplateMethods.Add(CheckFunc);
					return false;
				}
			});

			for (auto* TemplateFunction : TemplateMethods)
			{
				auto* FunctionInstance = Engine->GenerateTemplateFunction(Type, TemplateFunction);
				if (Ref.MatchesSignature(*this, FunctionInstance))
				{
					FoundFunction = FunctionInstance;
					break;
				}
			}
		}
		else
		{
			Type->FindMethodUntil(*Ref.Name, [&](asCScriptFunction* CheckFunc)
			{
				if (Ref.MatchesSignature(*this, CheckFunc))
				{
					FoundFunction = CheckFunc;
					return true;
				}
				return false;
			});
		}

		if (FoundFunction == nullptr)
		{
			// See if we can find the function in one of the object's behaviors instead
			// of in its method table.
			auto& beh = Type->beh;
			auto CheckBeh = [&](int BehId)
			{
				if (FoundFunction != nullptr)
					return;
				if (BehId == 0)
					return;

				auto* BehFunction = Engine->GetScriptFunction(BehId);
				if (BehFunction->name == *Ref.Name)
				{
					if (BehFunction->traits.GetTrait(asTRAIT_GENERIC_TEMPLATE_FUNCTION))
						BehFunction = Engine->GenerateTemplateFunction(Type, BehFunction);

					if (Ref.MatchesSignature(*this, BehFunction))
					{
						FoundFunction = BehFunction;
					}
				}
			};

			CheckBeh(beh.factory);
			CheckBeh(beh.copyfactory);
			CheckBeh(beh.construct);
			CheckBeh(beh.copyconstruct);
			CheckBeh(beh.destruct);
			CheckBeh(beh.copy);
			CheckBeh(beh.templateCallback);

			for (int32 i = 0, Count = beh.constructors.GetLength(); i < Count; ++i)
				CheckBeh(beh.constructors[i]);

			for (int32 i = 0, Count = beh.factories.GetLength(); i < Count; ++i)
				CheckBeh(beh.factories[i]);
		}

		checkf(FoundFunction != nullptr,
			TEXT("Angelscript reference to function '%s' in type '%s' could not be found"),
			ANSI_TO_TCHAR(*Ref.Name), ANSI_TO_TCHAR(Type->GetName()));
	}
	else
	{
		asSNameSpace* ns = GetNamespace(Ref.Namespace);
		if (Ref.Module.Len() != 0)
		{
			// Look up global script function from a module
                                                                                                                       
			asCModule* Module = FindModuleForPrecompiledReference(Engine, Ref.Module);
			checkf(Module != nullptr,
				TEXT("Module '%s' for angelscript reference to function '%s' could not be found"),
				ANSI_TO_TCHAR(*Ref.Module), ANSI_TO_TCHAR(*Ref.Name));
                                                                                                                     
			Module->globalFunctions.FindAllUntil(*Ref.Name, ns, [&](asCScriptFunction* CheckFunc)
			{
				if (CheckFunc == nullptr)
					return false;

				if (!Ref.MatchesSignature(*this, CheckFunc))
					return false;

				FoundFunction = CheckFunc;
				return true;
			});

			checkf(FoundFunction != nullptr,
				TEXT("Angelscript reference to function '%s' in module '%s' could not be found"),
				ANSI_TO_TCHAR(*Ref.Name), ANSI_TO_TCHAR(*Ref.Module));
		}
		else
		{
			// Look up global system function bound to the engine
			Engine->registeredGlobalFuncTable.FindAllUntil(*Ref.Name, ns, [&](asCScriptFunction* CheckFunc)
			{
				if (!Ref.MatchesSignature(*this, CheckFunc))
					return false;

				FoundFunction = CheckFunc;
				return true;
			});

			checkf(FoundFunction != nullptr,
				TEXT("Angelscript reference to global system function '%s' could not be found"),
				ANSI_TO_TCHAR(*Ref.Name));
		}
	}

	CachedPointerReferences.Add(Reference.OldReference, FoundFunction);

	if (bAddRef)
		FoundFunction->AddRefInternal();
	if (bMarkInUse)
		FoundFunction->isInUse = true;
	return FoundFunction;
}


FAngelscriptPrecompiledReference FAngelscriptPrecompiledData::ReferenceFunctionId(int FunctionId)
{
	if (FunctionId == 0)
		return FAngelscriptPrecompiledReference{ 0 };

	asCScriptFunction* Function = Engine->GetScriptFunction(FunctionId);

	check(Function->GetId() == FunctionId);

	ReferenceFunction(Function);
	return FAngelscriptPrecompiledReference{ (int64)FunctionId };
}

int FAngelscriptPrecompiledData::GetFunctionId(const FAngelscriptPrecompiledReference& Reference, bool bAddRef, bool bMarkInUse)
{
	if (Reference.OldReference == 0)
		return 0;

	int64* FoundPointer = FunctionIdReferenceToPointer.Find((int)Reference.OldReference);
	checkf(FoundPointer != nullptr, TEXT("Loaded an angelscript function id that wasn't saved properly!"));

	asCScriptFunction* Function = GetFunction(FAngelscriptPrecompiledReference{ *FoundPointer }, bAddRef, bMarkInUse);
	return Function->GetId();
}

FAngelscriptPrecompiledReference FAngelscriptPrecompiledData::ReferenceGlobalVariable(void* GlobalPtr, FString* OutName)
{
	if (GlobalPtr == nullptr)
		return FAngelscriptPrecompiledReference{ 0 };

	int64 Pointer = (int64)(SIZE_T)GlobalPtr;
	if (!GlobalReferences.Contains(Pointer))
	{
		FAngelscriptGlobalReference Ref;

		if (asCGlobalProperty** PropertyPtr = Engine->varAddressMap.Find(GlobalPtr))
		{
			// This is a global variable managed by the engine
			asCGlobalProperty* Property = *PropertyPtr;

			Ref.Name = Property->name.AddressOf();
			Ref.Namespace = Property->nameSpace->GetName();

			if (Property->module != nullptr)
				Ref.Module = Property->module->name.AddressOf();

			if (OutName != nullptr)
				*OutName = Ref.Name.UnrealString();
		}
		else
		{
			// This is a string literal global
			Ref.bIsString = true;
			Ref.Name.AssignAsUTF8(*(FString*)GlobalPtr);

			if (OutName != nullptr)
				*OutName = *(FString*)GlobalPtr;
		}

		GlobalReferences.Add(Pointer, Ref);
	}

	return FAngelscriptPrecompiledReference{ Pointer };
}

void* FAngelscriptPrecompiledData::GetGlobalVariable(const FAngelscriptPrecompiledReference& Reference, asCGlobalProperty** OutProperty)
{
	if (Reference.OldReference == 0)
	{
		if (OutProperty != nullptr)
			*OutProperty = nullptr;
		return nullptr;
	}

	// Check if it's in the cache
	void** GlobalPtr = CachedPointerReferences.Find(Reference.OldReference);
	if (GlobalPtr != nullptr)
	{
		auto* Property = (asCGlobalProperty*)*GlobalPtr;
		if (OutProperty != nullptr)
			*OutProperty = Property;
		return Property->memory;
	}

	FAngelscriptScopeTotalTimer Timer(TIMER_GlobalLookup);

	// Do the reference lookup
	FAngelscriptGlobalReference* RefPtr = GlobalReferences.Find(Reference.OldReference);
	checkf(RefPtr != nullptr, TEXT("Loaded an angelscript global reference that wasn't saved properly!"));

	FAngelscriptGlobalReference& Ref = *RefPtr;

	asCGlobalProperty* Property = nullptr;

	if (Ref.bIsString)
	{
		// Don't cache here, we need to create a new string for every reference
		if (OutProperty != nullptr)
			*OutProperty = nullptr;

		return new FString(Ref.Name.UnrealString_UTF8());
	}
	else
	{
		asSNameSpace* ns = GetNamespace(Ref.Namespace);

		if (Ref.Module.Len() != 0)
		{
			// Look up a script global from a module
                                                                                                                     
			asCModule* Module = FindModuleForPrecompiledReference(Engine, Ref.Module);
			checkf(Module != nullptr,
				TEXT("Module '%s' for angelscript global reference to '%s' could not be found"),
				ANSI_TO_TCHAR(*Ref.Module), ANSI_TO_TCHAR(*Ref.Name));
                                                                                                                   
			Property = Module->scriptGlobals.FindFirst(*Ref.Name, ns);
		}
		else
		{
			// Look up an system global from the engine
			Property = Engine->registeredGlobalPropTable.FindFirst(*Ref.Name, ns);
		}

		check(Property->memory != nullptr);
		CachedPointerReferences.Add(Reference.OldReference, Property);
	}

	if (OutProperty != nullptr)
		*OutProperty = Property;
	return Property->memory;
}

FAngelscriptPrecompiledReference FAngelscriptPrecompiledData::ReferenceProperty(int Offset, int TypeId, asCObjectProperty** OutProperty, asCObjectType** OutObjectType)
{
	auto* TypeInfo = (asCObjectType*)Engine->GetTypeInfoById(TypeId);
	check(TypeInfo != nullptr);
	asCObjectType* FromType = nullptr;
	asCObjectProperty* Property = TypeInfo->GetPropertyByOffset(Offset, &FromType);
	check(Property != nullptr);

	if (OutProperty != nullptr)
		*OutProperty = Property;
	if (OutObjectType != nullptr)
		*OutObjectType = FromType;

	int64 PropertyId = GetPropertyReferenceId(Offset, FromType->GetTypeId());
	if (PropertyReferences.Contains(PropertyId))
	{
		check(PropertyReferences[PropertyId].Name == Property->name.AddressOf());
		check(PropertyReferences[PropertyId].OldTypeId == FromType->GetTypeId());
		return FAngelscriptPrecompiledReference{ PropertyId };
	}

	ReferenceTypeId(FromType->GetTypeId());

	FAngelscriptPropertyReference PropRef;
	PropRef.Name = Property->name.AddressOf();
	PropRef.OldTypeId = FromType->GetTypeId();

	PropertyReferences.Add(PropertyId, PropRef);
	return FAngelscriptPrecompiledReference{PropertyId};
}

int64 FAngelscriptPrecompiledData::GetPropertyReferenceId(int Offset, int TypeId)
{
	return (((int64)TypeId) << 1) | (((int64)Offset) << 33) | (int64)1;
}

short FAngelscriptPrecompiledData::GetPropertyOffset(int OldOffset, int OldTypeId)
{
	return GetPropertyOffset(FAngelscriptPrecompiledReference{ GetPropertyReferenceId(OldOffset, OldTypeId) });
}

short FAngelscriptPrecompiledData::GetPropertyOffset(const FAngelscriptPrecompiledReference& Reference)
{
	if ((Reference.OldReference & 0xffffffff) == 1)
		return (short)((Reference.OldReference & 0xfffffffe00000000ll) >> 33);

	// Check if it's in the cache
	void** OffsetPtr = CachedPointerReferences.Find(Reference.OldReference);
	if (OffsetPtr != nullptr)
		return (short)(SIZE_T)*OffsetPtr;

	FAngelscriptScopeTotalTimer Timer(TIMER_PropertyLookup);
	FAngelscriptPropertyReference* Ref = PropertyReferences.Find(Reference.OldReference);
	if (Ref == nullptr)
	{
		short UseOldOffset = (short)((Reference.OldReference & 0xfffffffe00000000ll) >> 33);
		CachedPointerReferences.Add(Reference.OldReference, (void*)(SIZE_T)UseOldOffset);
		return UseOldOffset;
	}

	int32 TypeId = GetTypeId(FAngelscriptPrecompiledReference{ Ref->OldTypeId });
	auto* TypeInfo = (asCObjectType*)Engine->GetTypeInfoById(TypeId);
	check(TypeInfo != nullptr);

	asCObjectProperty* Property = TypeInfo->GetFirstProperty(*Ref->Name);
	check(Property != nullptr);

	void* OffsetAsPtr = (void*)(SIZE_T)Property->byteOffset;
	CachedPointerReferences.Add(Reference.OldReference, OffsetAsPtr);

	return (short)Property->byteOffset;
}

short FAngelscriptPrecompiledData::GetTypeSize(int NewTypeId, short OldSize)
{
	auto* TypeInfo = (asCObjectType*)Engine->GetTypeInfoById(NewTypeId);
	if (TypeInfo == nullptr)
		return OldSize;
	return TypeInfo->size;
}

void FAngelscriptPrecompiledData::AddRefTo(const class asCDataType& DataType)
{
	if (auto* TypeInfo = DataType.GetTypeInfo())
		TypeInfo->AddRefInternal();
}


void FAngelscriptPrecompiledData::PrepareToFinalizePrecompiledModules()
{
	if (FAngelscriptManager::bScriptDevelopmentMode)
		return;

	FJITDatabase& Database = FJITDatabase::Get();
	for (void** FuncPtr : Database.FunctionLookups)
	{
		*FuncPtr = GetFunction(
			FAngelscriptPrecompiledReference{ (int64)*FuncPtr },
			false
		);
	}

	for (void* SysPtr : Database.SystemFunctionPointerLookups)
	{
		auto* JitRef = (FJitRef_SystemFunctionPointer*)SysPtr;
		asCScriptFunction* Function = GetFunction(
			FAngelscriptPrecompiledReference{ (int64)JitRef->Pointer },
			false
		);

		asSSystemFunctionInterface* SysFunc = Function->sysFuncIntf;
		switch (SysFunc->callConv)
		{
		case ICC_THISCALL:
		case ICC_THISCALL_RETURNINMEM:
		case ICC_VIRTUAL_THISCALL:
		case ICC_VIRTUAL_THISCALL_RETURNINMEM:
			JitRef->Method = SysFunc->method;
		break;
		default:
			JitRef->Func = SysFunc->func;
		break;
		}
	}

	for (void** TypePtr : Database.TypeInfoLookups)
	{
		*TypePtr = GetTypeInfo(
			FAngelscriptPrecompiledReference{ (int64)*TypePtr },
			false
		);
	}

	for (void** GlobalPtr : Database.GlobalVarLookups)
	{
		*GlobalPtr = GetGlobalVariable(
			FAngelscriptPrecompiledReference{ (int64)*GlobalPtr },
			nullptr
		);
	}

	for (TPair<uint64,uint32*> OffsetPtr : Database.PropertyOffsetLookups)
	{
		*OffsetPtr.Value = (uint32)(SIZE_T)GetPropertyOffset(
			FAngelscriptPrecompiledReference{ (int64)OffsetPtr.Key }
		);
	}

	check(FAngelscriptManager::StaticNames.Num() == 0);
	FAngelscriptManager::StaticNames.Reserve(StaticNames.Num());
                                                                                                                       
	for (const FStringInArchive& StaticName : StaticNames)
		FAngelscriptManager::StaticNames.Add(FName(*StaticName.UnrealString()));

                                                                                                                     
#if AS_JIT_VERIFY_PROPERTY_OFFSETS
	for (TPair<uint64,SIZE_T> Element : Database.VerifyPropertyOffsets)
	{
		FAngelscriptPropertyReference* Ref = PropertyReferences.Find(Element.Key);
		if (!ensure(Ref != nullptr))
			continue;

		int32 TypeId = GetTypeId(FAngelscriptPrecompiledReference{ Ref->OldTypeId });
		auto* TypeInfo = (asCObjectType*)Engine->GetTypeInfoById(TypeId);
		check(TypeInfo != nullptr);

		asCObjectProperty* Property = TypeInfo->GetFirstProperty(*Ref->Name);
		check(Property != nullptr);

		checkf(Property->byteOffset == Element.Value, TEXT("Property offset for %s::%s differs between compile time and runtime"),
			StringCast<TCHAR>(TypeInfo->GetName()).Get(), StringCast<TCHAR>(Property->GetName()).Get());
	}

	for (TPair<uint64,SIZE_T> Element : Database.VerifyTypeSizes)
	{
		asCTypeInfo* TypeInfo = GetTypeInfo(FAngelscriptPrecompiledReference{ (int64)Element.Key }, false);
		check(TypeInfo != nullptr);

		checkf(TypeInfo->size == Element.Value, TEXT("Type size for %s differs between compile time and runtime"),
			StringCast<TCHAR>(TypeInfo->GetName()).Get());
	}

	for (TPair<uint64,SIZE_T> Element : Database.VerifyTypeAlignments)
	{
		asCTypeInfo* TypeInfo = GetTypeInfo(FAngelscriptPrecompiledReference{ (int64)Element.Key }, false);
		check(TypeInfo != nullptr);

		checkf(TypeInfo->alignment == Element.Value, TEXT("Type size for %s differs between compile time and runtime"),
			StringCast<TCHAR>(TypeInfo->GetName()).Get());
	}
#endif
}

                                                                                                          
void FAngelscriptPrecompiledData::ClearUnneededRuntimeData(bool bClearManager)
                                                                                                        
{
	FAngelscriptScopeTimer Timer(TEXT("ClearUnneededRuntimeData"));
                                                                                                          
    if (FCompileSurfaceRecipe::BeforeClear(Engine)) return;
                                                                                                        

	auto ClearObjectType = [&](asCObjectType* objType)
	{
		objType->propertyTable.EraseAll();
		objType->methodTable.EraseAll();
	};

	auto ClearEnumType = [](asCEnumType* enumType)
	{
		for (int32 i = 0, Count = enumType->enumValues.GetLength(); i < Count; ++i)
			asDELETE(enumType->enumValues[i], asSEnumValue);
		enumType->enumValues.Allocate(0, false);
	};

	for (int32 i = 0, Count = Engine->registeredObjTypes.GetLength(); i < Count; ++i)
	{
		asCObjectType* objType = Engine->registeredObjTypes[i];
		if (objType == nullptr)
			continue;
		ClearObjectType(objType);
	}

	for (int32 i = 0, Count = Engine->registeredEnums.GetLength(); i < Count; ++i)
	{
		asCEnumType* enumType = Engine->registeredEnums[i];
		if (enumType == nullptr)
			continue;
		ClearEnumType(enumType);
	}

	for (int32 i = 0, Count = Engine->scriptFunctions.GetLength(); i < Count; ++i)
	{
		asCScriptFunction* func = Engine->scriptFunctions[i];
		if (func == nullptr)
			continue;
		if (func->funcType == asFUNC_SYSTEM)
		{
			if (!func->isInUse)
			{
				asCObjectType* objType = func->objectType;
				bool bCanDelete = true;
				if (objType != nullptr)
				{
					if (objType->beh.construct == func->id)
						bCanDelete = false;
					else if (objType->beh.copy == func->id)
						bCanDelete = false;
					else if (objType->beh.factory == func->id)
						bCanDelete = false;
					else if (objType->beh.destruct == func->id)
						bCanDelete = false;
				}

				if (bCanDelete)
				{
					func->id = 0;
					asDELETE(func, asCScriptFunction);
					continue;
				}
			}
		}

		for( asUINT p = 0; p < func->CompileData->defaultArgs.GetLength(); p++ )
		{
			if( func->CompileData->defaultArgs[p] )
				asDELETE(func->CompileData->defaultArgs[p], asCString);
		}
		func->CompileData->defaultArgs.AllocateNoConstruct(0, false);

		func->CompileData->parameterNames.Allocate(0, false);
		func->CompileData->hiddenArgumentDefault.Allocate(0, false);
		func->CompileData.Reset();
	}

                                                                                                                     
	// Global properties and the engine function table still reference init functions.
	// Keep their IDs and internal references intact for normal engine teardown.
                                                                                                                   

	for (int32 i = 0, Count = Engine->scriptModules.GetLength(); i < Count; ++i)
	{
		auto* Module = Engine->scriptModules[i];
		if (Module == nullptr)
			continue;

		for (int32 j = 0, jCount = Module->classTypes.GetLength(); j < jCount; ++j)
		{
			asCObjectType* objType = Module->classTypes[j];
			if (objType == nullptr)
				continue;
			ClearObjectType(objType);
		}

		for (int32 j = 0, jCount = Module->enumTypes.GetLength(); j < jCount; ++j)
		{
			asCEnumType* enumType = Module->enumTypes[j];
			if (enumType == nullptr)
				continue;
			ClearEnumType(enumType);
		}

		Module->scriptGlobals.EraseAll();
		Module->scriptGlobalsList.AllocateNoConstruct(0, false);
		Module->globalFunctions.EraseAll();
		Module->globalFunctionList.AllocateNoConstruct(0, false);
		Module->allLocalTypes.EraseAll();
		Module->classTypes.AllocateNoConstruct(0, false);
		Module->enumTypes.AllocateNoConstruct(0, false);
		Module->scriptFunctions.AllocateNoConstruct(0, false);
		Module->PreClassData.Empty();
	}

	Engine->nameSpacesByName.EraseAll();
	Engine->scriptModulesByName.EraseAll();
	Engine->templateInstanceBuckets.Empty();
	Engine->allRegisteredTypesByName.EraseAll();
	Engine->allRegisteredTypes.EraseAll();
	Engine->registeredTemplateTypes.AllocateNoConstruct(0, false);
	Engine->registeredGlobalFuncs.AllocateNoConstruct(0, false);
	Engine->registeredGlobalFuncTable.EraseAll();
	Engine->registeredGlobalProps.AllocateNoConstruct(0, false);
	Engine->registeredGlobalPropTable.EraseAll();
	Engine->registeredEnums.AllocateNoConstruct(0, false);
	Engine->registeredTypeDefs.AllocateNoConstruct(0, false);
	Engine->registeredObjTypes.AllocateNoConstruct(0, false);
	Engine->nameSpaces.AllocateNoConstruct(1, false);
	Engine->varAddressMap.Empty();
	Engine->scriptFunctions.AllocateNoConstruct(Engine->scriptFunctions.GetLength(), true);
	Engine->scriptModules.AllocateNoConstruct(Engine->scriptModules.GetLength(), true);

#if !WITH_EDITOR
	Engine->typeIdToTypeInfo.Shrink();
#endif

	Engine->scriptSectionIndexMap.IterateAll([](auto* SectionName)
	{
		asDELETE(SectionName, ScriptSectionName);
	});
	Engine->scriptSectionNames.AllocateNoConstruct(0, false);
	Engine->scriptSectionIndexMap.EraseAll();
	Engine->allScriptDeclaredTypes.EraseAll();

                                                                                                          
	if (!bClearManager) return;
                                                                                                        
	auto& Manager = FAngelscriptManager::Get();
	Manager.ActiveModules.Empty();
	Manager.BoundBlueprintEventArgumentSpecializations.Empty();
	Manager.ModulesByScriptModule.Empty();
#if AS_CAN_HOTRELOAD
	Manager.ActiveClassesByName.Empty();
	Manager.ActiveLiteralAssetsByName.Empty();
	Manager.ActiveDelegatesByName.Empty();
	Manager.ActiveEnumsByName.Empty();
#endif

	extern TMap<UClass*, TMap<FString, UFunction*>> GBlueprintEventsByScriptName;
	GBlueprintEventsByScriptName.Empty();
}

FAngelscriptPrecompiledData::FAngelscriptPrecompiledData(asIScriptEngine* InEngine)
                                                                                                       
	: AllocMark(GetScriptPreallocatedMemStack())
                                                                                                     
	, Engine((asCScriptEngine*)InEngine)
{
	DataGuid = FGuid::NewGuid();
                                                                                                                 
	ClassesLoadedFromPrecompiledData = MakeShared<TMap<void*, const FAngelscriptPrecompiledClass*>>();
                                                                                                               
}

FAngelscriptPrecompiledData::~FAngelscriptPrecompiledData()
{
}

int32 FAngelscriptPrecompiledData::GetCurrentBuildIdentifier()
{
                                                                                                           
	const int32 Configuration = []() -> int32
	{
                                                                                                         
#if UE_BUILD_DEBUG
	return 1;
#elif UE_BUILD_DEVELOPMENT
	return 2;
#elif UE_BUILD_TEST
	return 3;
#elif UE_BUILD_SHIPPING
	return 4;
#else
	return -1;
#endif
                                                                                                         
	}();
	// Bind the stored member flag to the destructor bytecode that implements it.
	const int32 MemberProtocolIdentifier = Configuration == -1 ? -1 : (Configuration | (1 << 8));
                                                                                                       
                                                                                                                  
	return MemberProtocolIdentifier;
                                                                                                                
}

bool FAngelscriptPrecompiledData::IsValidForCurrentBuild()
{
	return BuildIdentifier == GetCurrentBuildIdentifier() && BuildIdentifier != -1;
}

void FAngelscriptPrecompiledData::InitFromActiveScript()
{
	BuildIdentifier = GetCurrentBuildIdentifier();

	int32 ModuleCount = Engine->GetModuleCount();
	Modules.Reserve(ModuleCount);
	for (int32 i = 0; i < ModuleCount; ++i)
	{
		asCModule* Module = (asCModule*)Engine->GetModuleByIndex(i);
		ModuleDesc = FAngelscriptManager::Get().GetModule(Module);

		FString ModuleName = Module->GetName();
		Modules.FindOrAdd(ModuleName).InitFrom(*this, Module);
	}

	for (const FName& StaticName : FAngelscriptManager::StaticNames)
		StaticNames.Add(StaticName.ToString());
}


void FAngelscriptPrecompiledData::Save(const FString& Filename)
{
	TArray<uint8> Data;
	FMemoryWriter Writer(Data, true);
	Writer.SetIsPersistent(true);
	Writer.SetWantBinaryPropertySerialization(true);

	Writer << *this;

	FFileHelper::SaveArrayToFile(Data, *Filename);
}



void FAngelscriptPrecompiledData::Load(const FString& Filename)
{
	CachedPointerReferences.Reserve(32000);
	ProcessedFunctionToId.Reserve(16000);

	{
		FAngelscriptScopeTimer Timer(TEXT("read precompiled data from disk"));
                                                                                                 
		BuildIdentifier = -1;
		if (!FFileHelper::LoadFileToArray(LoadedData, *Filename))
			return;
                                                                                               
	}


	FMemoryReaderWithPtr Reader(LoadedData);
	Reader.SetIsPersistent(true);
	Reader.SetWantBinaryPropertySerialization(true);

	Reader << *this;
                                                                                                     
	if (Reader.IsError() || Reader.Tell() != Reader.TotalSize())
	{
		BuildIdentifier = -1;
		UE_LOG(Angelscript, Warning, TEXT("ASR-PRECOMPILED-INVALID-DATA: incomplete or malformed cache"));
	}
                                                                                                   


}

uint32 FAngelscriptPrecompiledData::CreateFunctionId(asIScriptFunction* Function)
{
	uint32* Found = ProcessedFunctionToId.Find(Function);
	if (Found != nullptr)
		return *Found;

	uint32 Id = 0;
	if (Function->GetName()[0] == '\0')
	{
		// Functions with an empty name are global property init functions,
		// we don't need to be consistent with Ids for these
		// Rand() only has 15 bits of precision (???), so we do it twice
		Id = ((uint32)FMath::Rand() << 16) | ((uint32)FMath::Rand() & 0xffff);
	}
	else
	{
		// Generate a consistent Guid for the function, to improve iteration times
		auto* ScriptModule = Function->GetModule();
		if (ScriptModule != nullptr)
		{
			Id = HashCombine(Id, FCrc::StrCrc_DEPRECATED((const ANSICHAR*)ScriptModule->GetName()));
			Id = HashCombine(Id, (uint32)(size_t)ScriptModule->GetUserData());
		}

		auto* ObjectType = Function->GetObjectType();
		if (ObjectType != nullptr)
			Id = HashCombine(Id, FCrc::StrCrc_DEPRECATED((const ANSICHAR*)ObjectType->GetEngine()->GetTypeDeclaration(ObjectType->GetTypeId(), true)));

		Id = HashCombine(Id, FCrc::StrCrc_DEPRECATED((const ANSICHAR*)Function->GetDeclaration(true, true)));
	}

	// Make sure the ID is actually unique
	while (ProcessedIdToFunction.Contains(Id))
		++Id;

	ProcessedFunctionToId.Add(Function, Id);
	ProcessedIdToFunction.Add(Id, Function);
	return Id;
}

bool FAngelscriptPrecompiledData::GetIdForFunction(asIScriptFunction* Function, uint32& OutId)
{
	uint32* Found = ProcessedFunctionToId.Find(Function);
	if (Found == nullptr)
		return false;

	OutId = *Found;
	return true;
}

void FAngelscriptPrecompiledData::MapFunctionId(asIScriptFunction* Function, uint32 Id)
{
	ProcessedFunctionToId.Add(Function, Id);

	asIScriptFunction* PreviousFunction = ProcessedIdToFunction.FindRef(Id);
	check(PreviousFunction == nullptr);

	ProcessedIdToFunction.Add(Id, Function);
}

TArray<TSharedRef<FAngelscriptModuleDesc>> FAngelscriptPrecompiledData::GetModulesToCompile()
{
	AS_LLM_SCOPE

	FAngelscriptScopeTotalTimer Timer(TIMER_GetModulesToCompile);

	TArray<TSharedRef<FAngelscriptModuleDesc>> ModuleDescs;
	TMap<FString, TSharedPtr<FAngelscriptModuleDesc>> ModuleDescByName;
	FString ScriptRootDir = FAngelscriptManager::GetScriptRootDirectory();

	struct FDelayCompose
	{
		TSharedPtr<FAngelscriptClassDesc> ClassDesc;
		FStringInArchive ModuleName;
		FStringInArchive ClassName;
	};

                                                                                                                       
	for (auto& Elem : Modules)
                                                                                                                     
	{
		FAngelscriptPrecompiledModule& Module = Elem.Value;

		ModuleDesc = MakeShared<FAngelscriptModuleDesc>();
		ModuleDesc->ModuleName = Module.ModuleName.UnrealString();

		// * Handle any functions that need to be called post init
		for (FStringInArchive& FunctionStr : Module.PostInitFunctions)
			ModuleDesc->PostInitFunctions.Add(FunctionStr.UnrealString());

		// * Add the statics class for this module
		TSharedPtr<FAngelscriptClassDesc> StaticsClass;
		if (Module.StaticsClassName.Len() != 0)
		{
			StaticsClass = MakeShared<FAngelscriptClassDesc>();
			StaticsClass->ClassName = Module.StaticsClassName.UnrealString();
			StaticsClass->SuperClass = TEXT("UObject");
			StaticsClass->bIsStaticsClass = true;
			StaticsClass->bSuperIsCodeClass = true;
			StaticsClass->CodeSuperClass = UObject::StaticClass();
			StaticsClass->Meta.Add(TEXT("NotBlueprintable"), TEXT("true"));
			StaticsClass->Meta.Add(TEXT("IsBlueprintBase"), TEXT("false"));

			ModuleDesc->Classes.Add(StaticsClass.ToSharedRef());
		}

		// * Add static functions that were in the pre-processor
		for (FAngelscriptPrecompiledFunction& GlobalFunction : Module.Functions)
		{
			auto NewFunction = GlobalFunction.MakeDesc();
			if (NewFunction.IsValid())
				StaticsClass->Methods.Add(NewFunction.ToSharedRef());
		}

		// * Add classes that were in the pre-processor
		for (FAngelscriptPrecompiledClass& Class : Module.Classes)
		{
			if (!Class.bIsInPreprocessor)
				continue;

			ClassDesc = MakeShared<FAngelscriptClassDesc>();
			ClassDesc->ClassName = Class.ClassName.UnrealString();
			ClassDesc->SuperClass = Class.SuperClass.UnrealString();
			ClassDesc->bSuperIsCodeClass = Class.bSuperIsCodeClass;

			if(Class.CodeSuperClass.Len() != 0)
			{
				ClassDesc->CodeSuperClass = FindObject<UClass>(nullptr, ANSI_TO_TCHAR(*Class.CodeSuperClass));
				check(ClassDesc->CodeSuperClass != nullptr);
			}

			ClassDesc->bAbstract = Class.bAbstract;
			ClassDesc->bTransient = Class.bTransient;
			ClassDesc->bHideDropdown = Class.bHideDropdown;
			ClassDesc->bIsDeprecatedClass = Class.bIsDeprecatedClass;
			ClassDesc->ConfigName = Class.ConfigName.UnrealString();
			ClassDesc->bIsStruct = (Class.Flags & asOBJ_VALUE) != 0;
			ClassDesc->StaticClassGlobalVariableName = Class.StaticClassGlobalVariableName.UnrealString();
			if (Class.bPlaceableOverride)
				ClassDesc->bPlaceable = Class.bPlaceable;
			else
				ClassDesc->bPlaceable.Reset();
			ClassDesc->bDefaultToInstanced = Class.bDefaultToInstanced;
			ClassDesc->bEditInlineNew = Class.bEditInlineNew;
			
			if (Class.Namespace.Len() > 0)
			{
				ClassDesc->Namespace = TOptional<FString>(Class.Namespace.UnrealString());
			}
			else
			{
				ClassDesc->Namespace = TOptional<FString>();
			}

			if (Class.ComposeOntoClassName.Len() != 0)
				ClassDesc->ComposeOntoClass = Class.ComposeOntoClassName.UnrealString();

			for (int32 i = 0, MetaCount = Class.MetaSpec.Num(); i < MetaCount; ++i)
			{
				ClassDesc->Meta.Add(
					ANSI_TO_TCHAR(*Class.MetaSpec[i]),
					Class.MetaValues[i].UnrealString()
				);
			}

			// * Add properties into the class
			for (FAngelscriptPrecompiledProperty& Property : Class.Properties)
			{
				if (!Property.bIsUnrealProperty)
					continue;

				PropertyDesc = MakeShared<FAngelscriptPropertyDesc>();
				PropertyDesc->PropertyName = Property.Name.UnrealString();

				for (int32 i = 0, MetaCount = Property.MetaSpec.Num(); i < MetaCount; ++i)
				{
					PropertyDesc->Meta.Add(
						ANSI_TO_TCHAR(*Property.MetaSpec[i]),
						Property.MetaValues[i].UnrealString()
					);
				}

				PropertyDesc->bBlueprintReadable = Property.bBlueprintReadable;
				PropertyDesc->bBlueprintWritable = Property.bBlueprintWritable;
				PropertyDesc->bEditConst = Property.bEditConst;
				PropertyDesc->bEditableOnDefaults = Property.bEditableOnDefaults;
				PropertyDesc->bEditableOnInstance = Property.bEditableOnInstance;
				PropertyDesc->bInstancedReference = Property.bInstancedReference;
				PropertyDesc->bPersistentInstance = Property.bPersistentInstance;
				PropertyDesc->bAdvancedDisplay = Property.bAdvancedDisplay;
				PropertyDesc->bTransient = Property.bTransient;
				PropertyDesc->bReplicated = Property.bReplicated;
				if (Property.bReplicated)
				{
					PropertyDesc->ReplicationCondition = (ELifetimeCondition)Property.ReplicationCondition;
					PropertyDesc->bRepNotify = Property.bRepNotify;
				}
				PropertyDesc->bSkipReplication = Property.bSkipReplication;
				PropertyDesc->bSkipSerialization = Property.bSkipSerialization;
				PropertyDesc->bSaveGame = Property.bSaveGame;
				PropertyDesc->bConfig = Property.bConfig;
				PropertyDesc->bInterp = Property.bInterp;
				PropertyDesc->bAssetRegistrySearchable = Property.bAssetRegistrySearchable;

				ClassDesc->Properties.Add(PropertyDesc.ToSharedRef());
			}

			// * Add functions into the class
			for (FAngelscriptPrecompiledFunction& Function : Class.Methods)
			{
				auto NewFunction = Function.MakeDesc();
				if(NewFunction.IsValid())
					ClassDesc->Methods.Add(NewFunction.ToSharedRef());
			}

			ModuleDesc->Classes.Add(ClassDesc.ToSharedRef());
		}

		// * Add delegate descriptors for this module
		for (FStringInArchive& Event : Module.DeclaredEvents)
		{
			auto DelegateDesc = MakeShared<FAngelscriptDelegateDesc>();
			DelegateDesc->DelegateName = Event.UnrealString();
			DelegateDesc->bIsMulticast = true;
			ModuleDesc->Delegates.Add(DelegateDesc);
		}

		for (FStringInArchive& Delegate : Module.DeclaredDelegates)
		{
			auto DelegateDesc = MakeShared<FAngelscriptDelegateDesc>();
			DelegateDesc->DelegateName = Delegate.UnrealString();
			DelegateDesc->bIsMulticast = false;
			ModuleDesc->Delegates.Add(DelegateDesc);
		}

		ModuleDescs.Add(ModuleDesc.ToSharedRef());
		ModuleDescByName.Add(ModuleDesc->ModuleName, ModuleDesc);
	}

	return ModuleDescs;
}

TSharedPtr<FAngelscriptFunctionDesc> FAngelscriptPrecompiledFunction::MakeDesc() const
{
	if (!bIsUFunction)
		return nullptr;

	auto FunctionDesc = MakeShared<FAngelscriptFunctionDesc>();
	FunctionDesc->FunctionName = UnrealFunctionName.UnrealString();
	FunctionDesc->ScriptFunctionName = FunctionName.UnrealString();

	for (int32 i = 0, MetaCount = MetaSpec.Num(); i < MetaCount; ++i)
	{
		FunctionDesc->Meta.Add(
			ANSI_TO_TCHAR(*MetaSpec[i]),
			MetaValues[i].UnrealString()
		);
	}

	FunctionDesc->bBlueprintCallable = bBlueprintCallable;
	FunctionDesc->bBlueprintOverride = bBlueprintOverride;
	FunctionDesc->bBlueprintEvent = bBlueprintEvent;
	FunctionDesc->bBlueprintPure = bBlueprintPure;
	FunctionDesc->bNetFunction = bNetFunction;
	FunctionDesc->bNetMulticast = bNetMulticast;
	FunctionDesc->bNetClient = bNetClient;
	FunctionDesc->bNetServer = bNetServer;
	FunctionDesc->bNetValidate = bNetValidate;
	FunctionDesc->bUnreliable = bUnreliable;
	FunctionDesc->bBlueprintAuthorityOnly = bBlueprintAuthorityOnly;
	FunctionDesc->bExec = bExec;
	FunctionDesc->bCanOverrideEvent = bCanOverrideEvent;
	FunctionDesc->bDevFunction = bDevFunction;
	FunctionDesc->bIsStatic = bIsStatic;
	FunctionDesc->bIsConstMethod = bIsConstMethod;
	FunctionDesc->bThreadSafe = bThreadSafe;
	FunctionDesc->bIsNoOp = bIsNoOp;

	return FunctionDesc;
}

void FAngelscriptPrecompiledData::OutputTimingData()
{
	FAngelscriptScopeTimer::OutputTime(TEXT("ProcessBytecode"), TIMER_ProcessBytecode);
	FAngelscriptScopeTimer::OutputTime(TEXT("CreateFunction"), TIMER_CreateFunction);
	FAngelscriptScopeTimer::OutputTime(TEXT(" -- LoadBytecode"), TIMER_LoadBytecode);
	FAngelscriptScopeTimer::OutputTime(TEXT(" -- CreateParameters"), TIMER_CreateParameters);
	FAngelscriptScopeTimer::OutputTime(TEXT("CreateFunctionSignature"), TIMER_CreateFunctionSignature);
	FAngelscriptScopeTimer::OutputTime(TEXT("CreateClass"), TIMER_CreateClass);
	FAngelscriptScopeTimer::OutputTime(TEXT("ProcessProperties"), TIMER_ProcessProperties);
	FAngelscriptScopeTimer::OutputTime(TEXT("CreateFunctions"), TIMER_CreateFunctions);
	FAngelscriptScopeTimer::OutputTime(TEXT("PreProcessFunctions"), TIMER_PreProcessFunctions);
	FAngelscriptScopeTimer::OutputTime(TEXT(" -- AppendProperties"), TIMER_AppendProperties);
	FAngelscriptScopeTimer::OutputTime(TEXT(" -- VirtualTableLookup"), TIMER_VirtualTableLookup);
	FAngelscriptScopeTimer::OutputTime(TEXT(" -- AppendShadowMethods"), TIMER_AppendShadowMethods);
	FAngelscriptScopeTimer::OutputTime(TEXT("ProcessFunctions"), TIMER_ProcessFunctions);
	FAngelscriptScopeTimer::OutputTime(TEXT("TypeInfoLookup"), TIMER_TypeInfoLookup);
	FAngelscriptScopeTimer::OutputTime(TEXT(" -- GetNamespace"), TIMER_GetNamespace);
	FAngelscriptScopeTimer::OutputTime(TEXT(" -- FindModuleForType"), TIMER_FindModuleForType);
	FAngelscriptScopeTimer::OutputTime(TEXT(" -- FindTypeInModule"), TIMER_FindTypeInModule);
	FAngelscriptScopeTimer::OutputTime(TEXT(" -- FindTypeInEngine"), TIMER_FindTypeInEngine);
	FAngelscriptScopeTimer::OutputTime(TEXT(" -- FindHardcodedType"), TIMER_FindHardcodedType);
	FAngelscriptScopeTimer::OutputTime(TEXT(" -- FindTemplateInstance"), TIMER_FindTemplateInstance);
	FAngelscriptScopeTimer::OutputTime(TEXT(" -- FindTemplateSubType"), TIMER_FindTemplateSubType);
	FAngelscriptScopeTimer::OutputTime(TEXT(" -- UpdateReferenceMap"), TIMER_UpdateReferenceMap);
	FAngelscriptScopeTimer::OutputTime(TEXT(" -- TypeReferenceFind"), TIMER_TypeReferenceFind);
	FAngelscriptScopeTimer::OutputTime(TEXT("FunctionLookup"), TIMER_FunctionLookup);
	FAngelscriptScopeTimer::OutputTime(TEXT("GlobalLookup"), TIMER_GlobalLookup);
	FAngelscriptScopeTimer::OutputTime(TEXT("PropertyLookup"), TIMER_PropertyLookup);
	FAngelscriptScopeTimer::OutputTime(TEXT("GetModulesToCompile"), TIMER_GetModulesToCompile);
}
