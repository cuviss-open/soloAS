// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptAutoBindDynamicTags.h"
#include "AngelscriptAutoBindDynamicTagPolicySession.h"
#include <atomic>

namespace AngelscriptAutoBind
{
	static std::atomic<uint64> GAutoBindDynamicTagSerial{0};
	static std::atomic<uint64> GAutoBindDynamicTagSession{0};
namespace
	{
		bool AllocateDynamicTagSerial(uint64& OutSerial)
		{
			uint64 Current = GAutoBindDynamicTagSerial.load(std::memory_order_relaxed);
			for (;;)
			{
				if (Current == MAX_uint64) return false;
				const uint64 Next = Current + 1;
				if (GAutoBindDynamicTagSerial.compare_exchange_weak(Current, Next,
					std::memory_order_relaxed, std::memory_order_relaxed))
				{
					OutSerial = Next;
					return true;
				}
			}
		}

		bool ParseTypeIdentity(const FAutoBindTypeToken& Token, FString& OutModule, FString& OutCppName)
		{
			TArray<FString> Parts;
			Token.Value.ParseIntoArray(Parts, TEXT("|"), false);
			if (Parts.Num() != 4 || Parts[0] != TEXT("ASAB.TypeToken.v1")
				|| !Parts[2].StartsWith(TEXT("module=")) || !Parts[3].StartsWith(TEXT("cpp="))) return false;
			OutModule = Parts[2].RightChop(7);
			OutCppName = Parts[3].RightChop(4);
			return !OutModule.IsEmpty() && !OutCppName.IsEmpty();
		}

		bool ParseFamilyIdentity(const FAutoBindFamilyToken& Token, FString& OutModule, FString& OutRootName)
		{
			TArray<FString> Parts;
			Token.Value.ParseIntoArray(Parts, TEXT("|"), false);
			if (Parts.Num() != 3 || !Parts[1].StartsWith(TEXT("module=")) || !Parts[2].StartsWith(TEXT("root="))) return false;
			OutModule = Parts[1].RightChop(7);
			OutRootName = Parts[2].RightChop(5);
			return !OutModule.IsEmpty() && !OutRootName.IsEmpty();
		}

		bool ContainsType(const FAutoBindDynamicFamilyDescriptor& Descriptor, const FAutoBindTypeToken& Type)
		{
			for (const FAutoBindTypeToken& Candidate : Descriptor.Types)
			{
				if (Candidate.Value == Type.Value) return true;
			}
			return false;
		}

		bool IsKnownnessValue(EAutoBindDynamicKnownness Value)
		{
			return Value == EAutoBindDynamicKnownness::Unknown
				|| Value == EAutoBindDynamicKnownness::PropagatedKnown
				|| Value == EAutoBindDynamicKnownness::FreshOwnRTTI
				|| Value == EAutoBindDynamicKnownness::ExactFactory;
		}

		bool IsSessionTagEpoch(const FAutoBindDynamicTag& Tag, uint64 Epoch)
		{
			return Tag.GetIdentity().IsValid() && Tag.GetIdentity()->Epoch == Epoch;
		}

		bool IsSessionRequestFamilyConsistent(
			const FDynamicTagPolicyRequest& Request,
			const FAutoBindDynamicTag& Tag)
		{
			return Request.FamilyKey.IsEmpty()
				|| (Tag.GetIdentity().IsValid()
					&& Tag.GetIdentity()->FamilyToken.Value == Request.FamilyKey);
		}
	}

	const TCHAR* LexAutoBindDynamicTagFailureReason(EAutoBindDynamicTagFailureReason Reason)
	{
		switch (Reason)
		{
		case EAutoBindDynamicTagFailureReason::None: return TEXT("none");
		case EAutoBindDynamicTagFailureReason::InvalidIdentity: return TEXT("invalid-identity");
		case EAutoBindDynamicTagFailureReason::UnknownTag: return TEXT("unknown-tag");
		case EAutoBindDynamicTagFailureReason::StaleEpoch: return TEXT("stale-epoch");
		case EAutoBindDynamicTagFailureReason::CrossFamily: return TEXT("cross-family");
		case EAutoBindDynamicTagFailureReason::NotDerived: return TEXT("not-derived");
		case EAutoBindDynamicTagFailureReason::InvalidTarget: return TEXT("invalid-target");
		case EAutoBindDynamicTagFailureReason::FamilyNotOptedIn: return TEXT("family-not-opted-in");
		case EAutoBindDynamicTagFailureReason::DescriptorNotFrozen: return TEXT("descriptor-not-frozen");
		case EAutoBindDynamicTagFailureReason::Conflict: return TEXT("conflict");
		case EAutoBindDynamicTagFailureReason::OffThread: return TEXT("off-thread");
		case EAutoBindDynamicTagFailureReason::SerialExhausted: return TEXT("serial-exhausted");
		default: return TEXT("unknown-reason");
		}
	}

	bool FAutoBindDynamicFamilyDescriptor::IsValid() const
	{
		if (!FamilyToken.IsValid() || Epoch == 0 || Types.Num() == 0 || !FrozenGraph.IsValid() || !FrozenGraph->IsValid()) return false;
		FString FamilyModule;
		FString RootName;
		if (!ParseFamilyIdentity(FamilyToken, FamilyModule, RootName)) return false;
		const FAutoBindTypeToken RootToken = MakeAutoBindTypeToken(EAutoBindStructKind::Value, FName(*FamilyModule), RootName);
		if (!RootToken.IsValid()) return false;
		TSet<FString> Seen;
		bool bFoundRoot = false;
		for (const FAutoBindTypeToken& Type : Types)
		{
			FString TypeModule;
			FString TypeName;
			if (!Type.IsValid() || GetAutoBindTypeTokenKind(Type) != EAutoBindStructKind::Value
				|| !ParseTypeIdentity(Type, TypeModule, TypeName) || TypeModule != FamilyModule || Seen.Contains(Type.Value)) return false;
			if (Type == RootToken) bFoundRoot = true;
			Seen.Add(Type.Value);
		}
		if (!bFoundRoot || FrozenGraph->FindNode(RootToken) == nullptr) return false;
		if (FrozenGraph->GetNodes().Num() != Types.Num()) return false;
		for (const FAutoBindTypeFamilyNode& Node : FrozenGraph->GetNodes())
		{
			FString NodeModule;
			FString NodeName;
			if (!ContainsType(*this, Node.Token) || !ParseTypeIdentity(Node.Token, NodeModule, NodeName) || NodeModule != FamilyModule) return false;
			if (Node.Token != RootToken && !FrozenGraph->EvaluateSubtreeRelation(Node.Token, RootToken).bTopology) return false;
		}
		for (const FAutoBindTypeFamilyEdge& Edge : FrozenGraph->GetEdges())
			if (!ContainsType(*this, Edge.Derived) || !ContainsType(*this, Edge.Base)
				|| ( !Edge.DerivedOwnerModule.IsNone() && Edge.DerivedOwnerModule != FName(*FamilyModule) )
				|| !FrozenGraph->EvaluateConversion(Edge.Derived, Edge.Base).bAllowed) return false;
		return true;
	}

	FAutoBindDynamicTagLedger::FAutoBindDynamicTagLedger()
		: OwnerThreadId(FPlatformTLS::GetCurrentThreadId())
	{
	}

	void FAutoBindDynamicTagLedger::SetDiagnostic(EAutoBindDynamicTagFailureReason Reason)
	{
		LastDiagnostic = LexAutoBindDynamicTagFailureReason(Reason);
	}

	bool FAutoBindDynamicTagLedger::IsFrozen() const
	{
		return IsOwnerThread() && bFrozen;
	}

	bool FAutoBindDynamicTagLedger::IsOwnerThread() const
	{
		return OwnerThreadId == FPlatformTLS::GetCurrentThreadId();
	}

	const FAutoBindDynamicFamilyDescriptor* FAutoBindDynamicTagLedger::FindDescriptor(const FAutoBindFamilyToken& Family) const
	{
		const FAutoBindDynamicFamilyDescriptor* Best = nullptr;
		for (const FAutoBindDynamicFamilyDescriptor& Descriptor : Descriptors)
		{
			if (Descriptor.FamilyToken == Family && (Best == nullptr || Descriptor.Epoch > Best->Epoch)) Best = &Descriptor;
		}
		return Best;
	}

	bool FAutoBindDynamicTagLedger::RegisterFamily(const FAutoBindDynamicFamilyDescriptor& Descriptor)
	{
		if (!IsOwnerThread()) { SetDiagnostic(EAutoBindDynamicTagFailureReason::OffThread); return false; }
		const FAutoBindDynamicFamilyDescriptor* Current = FindDescriptor(Descriptor.FamilyToken);
		if (Current != nullptr && Descriptor.Epoch <= Current->Epoch) { SetDiagnostic(EAutoBindDynamicTagFailureReason::StaleEpoch); return false; }
		if (bFrozen && Current == nullptr) { SetDiagnostic(EAutoBindDynamicTagFailureReason::DescriptorNotFrozen); return false; }
		if (!Descriptor.IsValid()) { SetDiagnostic(EAutoBindDynamicTagFailureReason::InvalidIdentity); return false; }
		for (const FAutoBindTypeToken& Type : Descriptor.Types)
		{
			if (const FAutoBindFamilyToken* Existing = TypeOwners.Find(Type.Value))
			{
				if (*Existing != Descriptor.FamilyToken) { SetDiagnostic(EAutoBindDynamicTagFailureReason::Conflict); return false; }
			}
		}
		FAutoBindDynamicFamilyDescriptor Accepted = Descriptor;
		Accepted.bFrozen = bFrozen;
		Descriptors.Add(MoveTemp(Accepted));
		for (const FAutoBindTypeToken& Type : Descriptor.Types) TypeOwners.Add(Type.Value, Descriptor.FamilyToken);
		FAutoBindDynamicFamilyStats& Stats = Statistics.AddDefaulted_GetRef();
		Stats.FamilyToken = Descriptor.FamilyToken;
		Stats.Epoch = Descriptor.Epoch;
		return true;
	}

	bool FAutoBindDynamicTagLedger::FreezeDescriptors()
	{
		if (!IsOwnerThread()) { SetDiagnostic(EAutoBindDynamicTagFailureReason::OffThread); return false; }
		if (bFrozen) { SetDiagnostic(EAutoBindDynamicTagFailureReason::DescriptorNotFrozen); return false; }
		if (Descriptors.Num() == 0) { SetDiagnostic(EAutoBindDynamicTagFailureReason::InvalidIdentity); return false; }
		for (FAutoBindDynamicFamilyDescriptor& Descriptor : Descriptors) Descriptor.bFrozen = true;
		bFrozen = true;
		return true;
	}

	bool FAutoBindDynamicTagLedger::ValidateTagInput(const FAutoBindFamilyToken& Family, uint64 Epoch,
		const FAutoBindTypeToken& StaticType, const FAutoBindTypeToken* DynamicType,
		EAutoBindDynamicTagFailureReason& OutReason) const
	{
		OutReason = EAutoBindDynamicTagFailureReason::None;
		if (!bFrozen) { OutReason = EAutoBindDynamicTagFailureReason::DescriptorNotFrozen; return false; }
		if (!Family.IsValid() || Epoch == 0 || !StaticType.IsValid()
			|| (DynamicType != nullptr && !DynamicType->Value.IsEmpty() && !DynamicType->IsValid()))
		{
			OutReason = EAutoBindDynamicTagFailureReason::InvalidIdentity;
			return false;
		}
		const FAutoBindDynamicFamilyDescriptor* Descriptor = FindDescriptor(Family);
		if (Descriptor == nullptr) { OutReason = EAutoBindDynamicTagFailureReason::CrossFamily; return false; }
		if (!Descriptor->bFrozen) { OutReason = EAutoBindDynamicTagFailureReason::DescriptorNotFrozen; return false; }
		if (!Descriptor->bOptIn) { OutReason = EAutoBindDynamicTagFailureReason::FamilyNotOptedIn; return false; }
		if (Descriptor->Epoch != Epoch) { OutReason = EAutoBindDynamicTagFailureReason::StaleEpoch; return false; }
		if (!ContainsType(*Descriptor, StaticType)) { OutReason = EAutoBindDynamicTagFailureReason::CrossFamily; return false; }
		if (DynamicType != nullptr && !DynamicType->Value.IsEmpty() && !ContainsType(*Descriptor, *DynamicType))
		{
			OutReason = EAutoBindDynamicTagFailureReason::CrossFamily;
			return false;
		}
		return true;
	}

	bool FAutoBindDynamicTagLedger::ValidateTag(const FAutoBindDynamicTag& Tag, EAutoBindDynamicTagFailureReason& OutReason) const
	{
		OutReason = EAutoBindDynamicTagFailureReason::None;
		if (Tag.IsEmpty() || !Tag.StaticViewToken.IsValid())
		{
			OutReason = EAutoBindDynamicTagFailureReason::InvalidIdentity;
			return false;
		}
		const FAutoBindTagIdentity& Identity = *Tag.Identity;
		const FAutoBindDynamicFamilyDescriptor* Descriptor = FindDescriptor(Identity.FamilyToken);
		if (Descriptor == nullptr) { OutReason = EAutoBindDynamicTagFailureReason::CrossFamily; return false; }
		if (!Descriptor->bFrozen) { OutReason = EAutoBindDynamicTagFailureReason::DescriptorNotFrozen; return false; }
		if (!Descriptor->bOptIn) { OutReason = EAutoBindDynamicTagFailureReason::FamilyNotOptedIn; return false; }
		if (Descriptor->Epoch != Identity.Epoch) { OutReason = EAutoBindDynamicTagFailureReason::StaleEpoch; return false; }
		if (!ContainsType(*Descriptor, Tag.StaticViewToken)) { OutReason = EAutoBindDynamicTagFailureReason::CrossFamily; return false; }
		if ((Identity.Knownness == EAutoBindDynamicKnownness::Unknown) != Identity.DynamicToken.Value.IsEmpty()
			|| (!Identity.DynamicToken.Value.IsEmpty() && (!Identity.DynamicToken.IsValid() || !ContainsType(*Descriptor, Identity.DynamicToken))))
		{
			OutReason = EAutoBindDynamicTagFailureReason::InvalidIdentity;
			return false;
		}
		return true;
	}

	bool FAutoBindDynamicTagLedger::MakeExactFactoryTag(const FAutoBindFamilyToken& Family, uint64 Epoch,
		const FAutoBindTypeToken& StaticType, const FAutoBindTypeToken& DynamicType, FAutoBindDynamicTag& OutTag)
	{
		OutTag = FAutoBindDynamicTag{};
		if (!IsOwnerThread()) { SetDiagnostic(EAutoBindDynamicTagFailureReason::OffThread); return false; }
		EAutoBindDynamicTagFailureReason Reason;
		if (!ValidateTagInput(Family, Epoch, StaticType, &DynamicType, Reason)) { SetDiagnostic(Reason); return false; }
		const FAutoBindDynamicFamilyDescriptor* Descriptor = FindDescriptor(Family);
		if (!Descriptor->FrozenGraph->EvaluateConversion(DynamicType, StaticType).bAllowed) { SetDiagnostic(EAutoBindDynamicTagFailureReason::NotDerived); return false; }
		uint64 Serial = 0;
		if (!AllocateDynamicTagSerial(Serial)) { SetDiagnostic(EAutoBindDynamicTagFailureReason::SerialExhausted); return false; }
		TSharedPtr<FAutoBindTagIdentity> Identity = MakeShared<FAutoBindTagIdentity>();
		Identity->Serial = Serial;
		Identity->FamilyToken = Family;
		Identity->DynamicToken = DynamicType;
		Identity->Epoch = Epoch;
		Identity->Knownness = EAutoBindDynamicKnownness::ExactFactory;
		OutTag.Identity = MoveTemp(Identity);
		OutTag.StaticViewToken = StaticType;
		return true;
	}

	bool FAutoBindDynamicTagLedger::MakeFreshRTTITag(const FAutoBindFamilyToken& Family, uint64 Epoch,
		const FAutoBindTypeToken& StaticType, const FAutoBindTypeToken& DynamicType, FAutoBindDynamicTag& OutTag)
	{
		if (!MakeExactFactoryTag(Family, Epoch, StaticType, DynamicType, OutTag)) return false;
		TSharedPtr<FAutoBindTagIdentity> Identity = MakeShared<FAutoBindTagIdentity>(*OutTag.Identity);
		Identity->Knownness = EAutoBindDynamicKnownness::FreshOwnRTTI;
		OutTag.Identity = MoveTemp(Identity);
		return true;
	}

	bool FAutoBindDynamicTagLedger::MakeUnknownTag(const FAutoBindFamilyToken& Family, uint64 Epoch,
		const FAutoBindTypeToken& StaticType, FAutoBindDynamicTag& OutTag)
	{
		OutTag = FAutoBindDynamicTag{};
		if (!IsOwnerThread()) { SetDiagnostic(EAutoBindDynamicTagFailureReason::OffThread); return false; }
		EAutoBindDynamicTagFailureReason Reason;
		if (!ValidateTagInput(Family, Epoch, StaticType, nullptr, Reason)) { SetDiagnostic(Reason); return false; }
		uint64 Serial = 0;
		if (!AllocateDynamicTagSerial(Serial)) { SetDiagnostic(EAutoBindDynamicTagFailureReason::SerialExhausted); return false; }
		TSharedPtr<FAutoBindTagIdentity> Identity = MakeShared<FAutoBindTagIdentity>();
		Identity->Serial = Serial;
		Identity->FamilyToken = Family;
		Identity->Epoch = Epoch;
		Identity->Knownness = EAutoBindDynamicKnownness::Unknown;
		OutTag.Identity = MoveTemp(Identity);
		OutTag.StaticViewToken = StaticType;
		return true;
	}

	FAutoBindDynamicCastResult FAutoBindDynamicTagLedger::Upcast(const FAutoBindDynamicTag& Tag, const FAutoBindTypeToken& BaseType) const
	{
		FAutoBindDynamicCastResult Result;
		// Keep the result's attribution available for every failure that can read
		// the wrapper identity, including off-thread and invalid-target failures.
		// A successful upcast must carry the same family/epoch as its source tag.
		if (Tag.Identity.IsValid())
		{
			Result.FamilyToken = Tag.Identity->FamilyToken;
			Result.Epoch = Tag.Identity->Epoch;
		}
		if (!IsOwnerThread()) { Result.Reason = EAutoBindDynamicTagFailureReason::OffThread; return Result; }
		if (!ValidateTag(Tag, Result.Reason)) return Result;
		const FAutoBindDynamicFamilyDescriptor* Descriptor = FindDescriptor(Tag.Identity->FamilyToken);
		if (Descriptor == nullptr) { Result.Reason = EAutoBindDynamicTagFailureReason::CrossFamily; return Result; }
		if (!Descriptor->bFrozen) { Result.Reason = EAutoBindDynamicTagFailureReason::DescriptorNotFrozen; return Result; }
		if (!Descriptor->bOptIn) { Result.Reason = EAutoBindDynamicTagFailureReason::FamilyNotOptedIn; return Result; }
		if (Descriptor->Epoch != Tag.Identity->Epoch) { Result.Reason = EAutoBindDynamicTagFailureReason::StaleEpoch; return Result; }
		if (!BaseType.IsValid() || !ContainsType(*Descriptor, BaseType)) { Result.Reason = EAutoBindDynamicTagFailureReason::CrossFamily; return Result; }
		if (!Descriptor->FrozenGraph->EvaluateConversion(Tag.StaticViewToken, BaseType).bAllowed) { Result.Reason = EAutoBindDynamicTagFailureReason::NotDerived; return Result; }
		Result.bSuccess = true;
		Result.Result = Tag;
		Result.Result.StaticViewToken = BaseType;
		Result.Result.Identity = Tag.Identity;
		return Result;
	}

	FAutoBindDynamicCastResult FAutoBindDynamicTagLedger::Downcast(const FAutoBindDynamicTag& Tag, const FAutoBindTypeToken& DerivedType,
		const FAutoBindFamilyToken* RequestedFamily, uint64 RequestedEpoch)
	{
		FAutoBindDynamicCastResult Result;
		const bool bHasRequestedFamily = RequestedFamily != nullptr;
		Result.FamilyToken = bHasRequestedFamily ? *RequestedFamily : (Tag.Identity.IsValid() ? Tag.Identity->FamilyToken : FAutoBindFamilyToken{});
		Result.Epoch = bHasRequestedFamily ? RequestedEpoch : (Tag.Identity.IsValid() ? Tag.Identity->Epoch : 0);
		if (!IsOwnerThread()) { Result.Reason = EAutoBindDynamicTagFailureReason::OffThread; RecordDowncastResult(Result); return Result; }
		if (bHasRequestedFamily && RequestedEpoch == 0)
		{
			Result.Reason = EAutoBindDynamicTagFailureReason::InvalidIdentity;
			RecordDowncastResult(Result);
			return Result;
		}
		if (bHasRequestedFamily && Tag.Identity.IsValid() && Tag.Identity->FamilyToken != *RequestedFamily)
		{
			Result.Reason = EAutoBindDynamicTagFailureReason::CrossFamily;
			RecordDowncastResult(Result);
			return Result;
		}
		if (bHasRequestedFamily && Tag.Identity.IsValid() && Tag.Identity->Epoch != RequestedEpoch)
		{
			Result.Reason = EAutoBindDynamicTagFailureReason::StaleEpoch;
			RecordDowncastResult(Result);
			return Result;
		}
		if (!ValidateTag(Tag, Result.Reason)) { RecordDowncastResult(Result); return Result; }
		const FAutoBindDynamicFamilyDescriptor* Descriptor = FindDescriptor(Tag.Identity->FamilyToken);
		if (Descriptor == nullptr) { Result.Reason = EAutoBindDynamicTagFailureReason::CrossFamily; RecordDowncastResult(Result); return Result; }
		if (!Descriptor->bFrozen) { Result.Reason = EAutoBindDynamicTagFailureReason::DescriptorNotFrozen; RecordDowncastResult(Result); return Result; }
		if (!Descriptor->bOptIn) { Result.Reason = EAutoBindDynamicTagFailureReason::FamilyNotOptedIn; RecordDowncastResult(Result); return Result; }
		if (Descriptor->Epoch != Tag.Identity->Epoch) { Result.Reason = EAutoBindDynamicTagFailureReason::StaleEpoch; RecordDowncastResult(Result); return Result; }
		if (!DerivedType.IsValid() || !ContainsType(*Descriptor, DerivedType)) { Result.Reason = EAutoBindDynamicTagFailureReason::InvalidTarget; RecordDowncastResult(Result); return Result; }
		if (Tag.Identity->DynamicToken.Value.IsEmpty() || Tag.Identity->Knownness == EAutoBindDynamicKnownness::Unknown) { Result.Reason = EAutoBindDynamicTagFailureReason::UnknownTag; RecordDowncastResult(Result); return Result; }
		if (!Descriptor->FrozenGraph->EvaluateConversion(Tag.Identity->DynamicToken, Tag.StaticViewToken).bAllowed
			|| !Descriptor->FrozenGraph->EvaluateConversion(Tag.Identity->DynamicToken, DerivedType).bAllowed)
		{
			Result.Reason = EAutoBindDynamicTagFailureReason::NotDerived;
			RecordDowncastResult(Result);
			return Result;
		}
		Result.bSuccess = true;
		Result.Result = Tag;
		Result.Result.StaticViewToken = DerivedType;
		RecordDowncastResult(Result);
		return Result;
	}

	bool FAutoBindDynamicTagLedger::MergeObservation(const FAutoBindDynamicTag& InputTag,
		const FAutoBindTypeToken& DynamicType, EAutoBindDynamicKnownness Evidence, FAutoBindDynamicTag& OutTag)
	{
		if (!IsOwnerThread()) { SetDiagnostic(EAutoBindDynamicTagFailureReason::OffThread); return false; }
		OutTag = FAutoBindDynamicTag{};
		EAutoBindDynamicTagFailureReason TagReason;
		if (!ValidateTag(InputTag, TagReason))
		{
			SetDiagnostic(TagReason);
			return false;
		}
		if (!IsKnownnessValue(Evidence) || Evidence == EAutoBindDynamicKnownness::Unknown)
		{
			SetDiagnostic(Evidence == EAutoBindDynamicKnownness::Unknown ? EAutoBindDynamicTagFailureReason::UnknownTag : EAutoBindDynamicTagFailureReason::InvalidIdentity);
			return false;
		}
		if (DynamicType.IsValid() == false)
		{
			SetDiagnostic(EAutoBindDynamicTagFailureReason::InvalidIdentity);
			return false;
		}
		const FAutoBindDynamicFamilyDescriptor* Descriptor = FindDescriptor(InputTag.Identity->FamilyToken);
		if (Descriptor == nullptr || !Descriptor->bOptIn || Descriptor->Epoch != InputTag.Identity->Epoch
			|| !ContainsType(*Descriptor, DynamicType))
		{
			SetDiagnostic(EAutoBindDynamicTagFailureReason::CrossFamily);
			return false;
		}
		if (!Descriptor->FrozenGraph->EvaluateConversion(DynamicType, InputTag.StaticViewToken).bAllowed)
		{
			SetDiagnostic(EAutoBindDynamicTagFailureReason::NotDerived);
			return false;
		}
		if (!InputTag.Identity->DynamicToken.Value.IsEmpty() && InputTag.Identity->DynamicToken.Value != DynamicType.Value)
		{
			TSharedPtr<FAutoBindTagIdentity> Identity = MakeShared<FAutoBindTagIdentity>(*InputTag.Identity);
			Identity->DynamicToken.Value.Reset();
			Identity->Knownness = EAutoBindDynamicKnownness::Unknown;
			OutTag = InputTag;
			OutTag.Identity = MoveTemp(Identity);
			SetDiagnostic(EAutoBindDynamicTagFailureReason::Conflict);
			return false;
		}
		if (!InputTag.Identity->DynamicToken.Value.IsEmpty()
			&& InputTag.Identity->DynamicToken.Value == DynamicType.Value
			&& static_cast<uint8>(Evidence) <= static_cast<uint8>(InputTag.Identity->Knownness))
		{
			OutTag = InputTag;
			return true;
		}
		TSharedPtr<FAutoBindTagIdentity> Identity = MakeShared<FAutoBindTagIdentity>(*InputTag.Identity);
		Identity->DynamicToken = DynamicType;
		Identity->Knownness = PreferAutoBindDynamicKnownness(Identity->Knownness, Evidence);
		OutTag = InputTag;
		OutTag.Identity = MoveTemp(Identity);
		return true;
	}

	bool FAutoBindDynamicTagLedger::RecordLogicalDelivery(const FAutoBindDynamicTag& Tag, bool bEmpty)
	{
		if (bEmpty) return true;
		if (!IsOwnerThread()) { SetDiagnostic(EAutoBindDynamicTagFailureReason::OffThread); return false; }
		EAutoBindDynamicTagFailureReason Reason;
		if (!ValidateTag(Tag, Reason)) { SetDiagnostic(Reason); return false; }
		FAutoBindDynamicFamilyStats* Stats = nullptr;
		for (FAutoBindDynamicFamilyStats& Candidate : Statistics)
			if (Candidate.FamilyToken == Tag.Identity->FamilyToken && Candidate.Epoch == Tag.Identity->Epoch) { Stats = &Candidate; break; }
		if (Stats == nullptr) { SetDiagnostic(EAutoBindDynamicTagFailureReason::StaleEpoch); return false; }
		++Stats->LogicalDeliveries;
		if (Tag.IsKnown()) ++Stats->KnownDeliveries; else ++Stats->UnknownDeliveries;
		return true;
	}

	void FAutoBindDynamicTagLedger::RecordDowncastResult(const FAutoBindDynamicCastResult& Result)
	{
		if (!IsOwnerThread() || (!Result.bSuccess && Result.Reason == EAutoBindDynamicTagFailureReason::OffThread)) return;
		const FAutoBindFamilyToken& Family = Result.Result.Identity.IsValid() ? Result.Result.Identity->FamilyToken : Result.FamilyToken;
		const uint64 Epoch = Result.Result.Identity.IsValid() ? Result.Result.Identity->Epoch : Result.Epoch;
		if (Family.IsValid() && Epoch > 0)
		{
			for (FAutoBindDynamicFamilyStats& Stats : Statistics)
			{
				if (Stats.FamilyToken == Family && Stats.Epoch == Epoch)
				{
					++Stats.DowncastAttempts;
					if (Result.bSuccess)
					{
						++Stats.DowncastSuccesses;
					}
					else
					{
						++Stats.DowncastRejects;
						switch (Result.Reason)
						{
						case EAutoBindDynamicTagFailureReason::UnknownTag: ++Stats.UnknownRejects; break;
						case EAutoBindDynamicTagFailureReason::StaleEpoch: ++Stats.StaleRejects; break;
						case EAutoBindDynamicTagFailureReason::CrossFamily: ++Stats.CrossFamilyRejects; break;
						case EAutoBindDynamicTagFailureReason::NotDerived: ++Stats.NotDerivedRejects; break;
						case EAutoBindDynamicTagFailureReason::InvalidIdentity:
						case EAutoBindDynamicTagFailureReason::InvalidTarget: ++Stats.InvalidRejects; break;
						default: ++Stats.InvalidRejects; break;
						}
					}
					return;
				}
			}
		}
	}

	const FAutoBindDynamicFamilyStats* FAutoBindDynamicTagLedger::FindStats(const FAutoBindFamilyToken& Family, uint64 Epoch) const
	{
		if (!IsOwnerThread()) return nullptr;
		for (const FAutoBindDynamicFamilyStats& Stats : Statistics)
			if (Stats.FamilyToken == Family && Stats.Epoch == Epoch) return &Stats;
		return nullptr;
	}

	void FAutoBindDynamicTagLedger::ResetForTesting()
	{
		Descriptors.Reset();
		Statistics.Reset();
		TypeOwners.Reset();
		bFrozen = false;
		LastDiagnostic.Reset();
		OwnerThreadId = FPlatformTLS::GetCurrentThreadId();
	}

	FAutoBindDynamicTagPolicySession::FAutoBindDynamicTagPolicySession()
	{
		Session = GAutoBindDynamicTagSession.fetch_add(1, std::memory_order_relaxed) + 1;
		if (Session == 0)
		{
			Session = GAutoBindDynamicTagSession.fetch_add(1, std::memory_order_relaxed) + 1;
		}
	}

	FAutoBindDynamicTagPolicySession::~FAutoBindDynamicTagPolicySession()
	{
		if (bInstalled && IsInGameThread())
		{
			ShutdownPolicy();
		}
	}

	FString FAutoBindDynamicTagPolicySession::MakeCapabilityKey(uint64 InSession, uint64 Capability)
	{
		return FString::Printf(TEXT("%llu:%llu"),
			static_cast<unsigned long long>(InSession),
			static_cast<unsigned long long>(Capability));
	}

	bool FAutoBindDynamicTagPolicySession::InstallPolicy()
	{
		if (!IsInGameThread() || bInstalled || bSealed || Session == 0)
		{
			return false;
		}
		bInstalled = InstallDynamicTagPolicy(
			[this](const FDynamicTagPolicyRequest& Request, FDynamicTagPolicyResult& Result)
			{
				return HandleRequest(Request, Result);
			}, PolicyOwner);
		return bInstalled;
	}

	bool FAutoBindDynamicTagPolicySession::ShutdownPolicy()
	{
		if (!IsInGameThread() || !bInstalled)
		{
			return false;
		}
		bSealed = true;
		const bool bCleared = ClearDynamicTagPolicy(PolicyOwner);
		CapabilityTable.Reset();
		PolicyOwner = FDynamicTagPolicyOwnerHandle{};
		bInstalled = false;
		return bCleared;
	}

	bool FAutoBindDynamicTagPolicySession::ResolveWire(
		const Foundation::FPointerTagWire& Wire,
		FAutoBindDynamicTag& OutTag,
		FString& OutReason) const
	{
		OutTag = FAutoBindDynamicTag{};
		if (!Wire.IsWellFormed())
		{
			OutReason = TEXT("invalid-wire");
			return false;
		}
		if (Wire.Session != Session)
		{
			OutReason = TEXT("unknown-session");
			return false;
		}
		const FAutoBindDynamicTag* Tag = CapabilityTable.Find(MakeCapabilityKey(Wire.Session, Wire.Capability));
		if (Tag == nullptr || Tag->IsEmpty())
		{
			OutReason = TEXT("unknown-capability");
			return false;
		}
		if (!Tag->GetIdentity().IsValid() || Tag->GetIdentity()->Epoch != Wire.Epoch)
		{
			OutReason = TEXT("stale-epoch");
			return false;
		}
		OutTag = *Tag;
		return true;
	}

	bool FAutoBindDynamicTagPolicySession::PublishTag(
		const FAutoBindDynamicTag& Tag,
		Foundation::FPointerTagWire& OutWire)
	{
		OutWire = Foundation::FPointerTagWire{};
		if (!IsInGameThread() || bSealed || Tag.IsEmpty() || !Tag.GetIdentity().IsValid()
			|| Session == 0 || NextCapability == 0)
		{
			return false;
		}
		const uint64 Capability = NextCapability++;
		if (Capability == 0)
		{
			return false;
		}
		OutWire.Session = Session;
		OutWire.Capability = Capability;
		OutWire.Epoch = Tag.GetIdentity()->Epoch;
		if (!OutWire.IsWellFormed())
		{
			OutWire = Foundation::FPointerTagWire{};
			return false;
		}
		CapabilityTable.Add(MakeCapabilityKey(Session, Capability), Tag);
		return true;
	}

	bool FAutoBindDynamicTagPolicySession::ParseEvidence(
		const FString& Value,
		EAutoBindDynamicKnownness& OutEvidence) const
	{
		if (Value == TEXT("PropagatedKnown"))
		{
			OutEvidence = EAutoBindDynamicKnownness::PropagatedKnown;
			return true;
		}
		if (Value == TEXT("FreshOwnRTTI"))
		{
			OutEvidence = EAutoBindDynamicKnownness::FreshOwnRTTI;
			return true;
		}
		if (Value == TEXT("ExactFactory"))
		{
			OutEvidence = EAutoBindDynamicKnownness::ExactFactory;
			return true;
		}
		return false;
	}

	bool FAutoBindDynamicTagPolicySession::HandleRequest(
		const FDynamicTagPolicyRequest& Request,
		FDynamicTagPolicyResult& OutResult)
	{
		OutResult = FDynamicTagPolicyResult{};
		if (!IsInGameThread())
		{
			OutResult.Reason = TEXT("off-thread");
			return false;
		}
		if (bSealed)
		{
			OutResult.Reason = TEXT("sealed");
			return false;
		}
		const FAutoBindFamilyToken Family{Request.FamilyKey};
		const FAutoBindTypeToken StaticType{Request.StaticTypeKey};
		const FAutoBindTypeToken DynamicType{Request.DynamicTypeKey};
		FAutoBindDynamicTag Tag;
		FAutoBindDynamicTag ResultTag;
		FString Reason;
		FAutoBindDynamicCastResult CastResult;
		EAutoBindDynamicKnownness Evidence = EAutoBindDynamicKnownness::Unknown;

		switch (Request.Operation)
		{
		case EDynamicTagPolicyOperation::IssueExactFactory:
			if (!Ledger.MakeExactFactoryTag(Family, Request.Epoch, StaticType, DynamicType, Tag))
			{
				OutResult.Reason = Ledger.GetLastDiagnostic();
				return false;
			}
			break;
		case EDynamicTagPolicyOperation::IssueFreshOwnRTTI:
			if (!Ledger.MakeFreshRTTITag(Family, Request.Epoch, StaticType, DynamicType, Tag))
			{
				OutResult.Reason = Ledger.GetLastDiagnostic();
				return false;
			}
			break;
		case EDynamicTagPolicyOperation::IssueUnknown:
			if (!Ledger.MakeUnknownTag(Family, Request.Epoch, StaticType, Tag))
			{
				OutResult.Reason = Ledger.GetLastDiagnostic();
				return false;
			}
			break;
		case EDynamicTagPolicyOperation::Upcast:
			if (!ResolveWire(Request.Input, Tag, Reason))
			{
				OutResult.Reason = Reason;
				return false;
			}
			if (!IsSessionTagEpoch(Tag, Request.Epoch))
			{
				OutResult.Reason = TEXT("stale-epoch");
				return false;
			}
			if (!IsSessionRequestFamilyConsistent(Request, Tag))
			{
				OutResult.Reason = TEXT("cross-family");
				return false;
			}
			CastResult = Ledger.Upcast(Tag, StaticType);
			if (!CastResult.bSuccess)
			{
				OutResult.Reason = LexAutoBindDynamicTagFailureReason(CastResult.Reason);
				return false;
			}
			ResultTag = CastResult.Result;
			break;
		case EDynamicTagPolicyOperation::Downcast:
		{
			if (!ResolveWire(Request.Input, Tag, Reason))
			{
				OutResult.Reason = Reason;
				return false;
			}
			// Ledger.Downcast owns rejection ordering and accounting.  A static
			// view mismatch is represented as an invalid target, while family and
			// epoch are deliberately passed through so their buckets are recorded.
			const FAutoBindTypeToken RequestedTarget =
				StaticType.IsValid() && StaticType == Tag.GetStaticViewToken()
					? DynamicType : FAutoBindTypeToken{};
			CastResult = Ledger.Downcast(Tag, RequestedTarget, &Family, Request.Epoch);
			if (!CastResult.bSuccess)
			{
				OutResult.Reason = LexAutoBindDynamicTagFailureReason(CastResult.Reason);
				return false;
			}
			ResultTag = CastResult.Result;
			break;
		}
		case EDynamicTagPolicyOperation::MergeObservation:
			if (!ResolveWire(Request.Input, Tag, Reason))
			{
				OutResult.Reason = Reason;
				return false;
			}
			if (!IsSessionTagEpoch(Tag, Request.Epoch))
			{
				OutResult.Reason = TEXT("stale-epoch");
				return false;
			}
			if (!IsSessionRequestFamilyConsistent(Request, Tag))
			{
				OutResult.Reason = TEXT("cross-family");
				return false;
			}
			if (!ParseEvidence(Request.Evidence, Evidence))
			{
				OutResult.Reason = TEXT("invalid-evidence");
				return false;
			}
			if (!Ledger.MergeObservation(Tag, DynamicType, Evidence, ResultTag))
			{
				OutResult.Reason = Ledger.GetLastDiagnostic();
				return false;
			}
			break;
		case EDynamicTagPolicyOperation::ValidateWire:
			if (!ResolveWire(Request.Input, Tag, Reason))
			{
				OutResult.Reason = Reason;
				return false;
			}
			if (!IsSessionTagEpoch(Tag, Request.Epoch))
			{
				OutResult.Reason = TEXT("stale-epoch");
				return false;
			}
			{
				const FAutoBindDynamicCastResult Validation =
					Ledger.Upcast(Tag, Tag.GetStaticViewToken());
				if (!Validation.bSuccess)
				{
					OutResult.Reason = LexAutoBindDynamicTagFailureReason(Validation.Reason);
					return false;
				}
			}
			OutResult.Wire = Request.Input;
			OutResult.bSuccess = true;
			return true;
		case EDynamicTagPolicyOperation::RecordLogicalDelivery:
			if (Request.bEmptyDelivery)
			{
				const bool bRecorded = Ledger.RecordLogicalDelivery(FAutoBindDynamicTag{}, true);
				OutResult.bSuccess = bRecorded;
				return bRecorded;
			}
			if (!ResolveWire(Request.Input, Tag, Reason))
			{
				OutResult.Reason = Reason;
				return false;
			}
			if (!IsSessionTagEpoch(Tag, Request.Epoch))
			{
				OutResult.Reason = TEXT("stale-epoch");
				return false;
			}
			if (!IsSessionRequestFamilyConsistent(Request, Tag))
			{
				OutResult.Reason = TEXT("cross-family");
				return false;
			}
			if (!Ledger.RecordLogicalDelivery(Tag))
			{
				OutResult.Reason = Ledger.GetLastDiagnostic();
				return false;
			}
			OutResult.bSuccess = true;
			return true;
		default:
			OutResult.Reason = TEXT("invalid-operation");
			return false;
		}

		if (Request.Operation == EDynamicTagPolicyOperation::IssueExactFactory
			|| Request.Operation == EDynamicTagPolicyOperation::IssueFreshOwnRTTI
			|| Request.Operation == EDynamicTagPolicyOperation::IssueUnknown)
		{
			ResultTag = Tag;
		}
		if (!PublishTag(ResultTag, OutResult.Wire))
		{
			OutResult.Reason = TEXT("capability-allocation-failed");
			return false;
		}
		OutResult.bSuccess = true;
		return true;
	}

#if WITH_DEV_AUTOMATION_TESTS
	bool FAutoBindDynamicTagPolicySession::HandleRequestForTesting(
		const FDynamicTagPolicyRequest& Request,
		FDynamicTagPolicyResult& OutResult)
	{
		return HandleRequest(Request, OutResult);
	}

	bool FAutoBindDynamicTagPolicySession::PublishTestTagVariantForTesting(
		const Foundation::FPointerTagWire& SourceWire,
		const FAutoBindFamilyToken& Family,
		uint64 Epoch,
		Foundation::FPointerTagWire& OutWire)
	{
		OutWire = Foundation::FPointerTagWire{};
		if (!IsInGameThread() || bSealed)
		{
			return false;
		}
		FAutoBindDynamicTag SourceTag;
		FString Reason;
		if (!ResolveWire(SourceWire, SourceTag, Reason))
		{
			return false;
		}
		FAutoBindDynamicTag VariantTag;
		if (!Ledger.MakeTestTagVariant(SourceTag, Family, Epoch, VariantTag))
		{
			return false;
		}
		return PublishTag(VariantTag, OutWire);
	}

	void FAutoBindDynamicTagPolicySession::SealForTesting()
	{
		bSealed = true;
		CapabilityTable.Reset();
	}
#endif

#if WITH_DEV_AUTOMATION_TESTS
	bool FAutoBindDynamicTagLedger::MakeTestTagVariant(const FAutoBindDynamicTag& Source,
		const FAutoBindFamilyToken& Family, uint64 Epoch, FAutoBindDynamicTag& OutTag)
	{
		OutTag = FAutoBindDynamicTag{};
		if (!IsOwnerThread() || Source.IsEmpty() || !Family.IsValid() || Epoch == 0) return false;
		TSharedPtr<FAutoBindTagIdentity> Identity = MakeShared<FAutoBindTagIdentity>(*Source.Identity);
		Identity->FamilyToken = Family;
		Identity->Epoch = Epoch;
		OutTag.Identity = MoveTemp(Identity);
		OutTag.StaticViewToken = Source.StaticViewToken;
		return true;
	}

	void SetAutoBindDynamicTagSerialForTesting(uint64 Value)
	{
		GAutoBindDynamicTagSerial.store(Value, std::memory_order_relaxed);
	}
#endif
}
