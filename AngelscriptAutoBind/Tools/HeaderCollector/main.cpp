// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include <clang-c/Index.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace
{
struct Options
{
	std::string Header;
	std::string HeaderRoot;
	std::string ProjectRoot;
	std::string Output;
	std::string FailureOutput;
	std::string TargetModule;
	std::string DeclaringModule;
	std::string EngineProfile;
	std::string Target;
	std::string Platform;
	std::string Config;
	std::string EngineProvenance;
	std::string UbtProvenance;
	std::string InputDigest;
	std::string ToolVersion;
	std::string ToolSha256;
	std::string CompileCommand;
	std::string CompileCommandDigest;
	std::string CompileArgsFile;
	std::string PublicProbeInclude;
	bool ReflectedTypesOnly = false;
	int CompileMatchCount = 0;
	std::vector<std::string> CompileArgs;
};

struct VariableReference
{
    std::string CanonicalName, MangledName, HeaderPath;
};

struct Symbol
{
	std::string TargetModule;
	std::string DeclaringModule;
	std::string CanonicalName;
	std::string Kind = "type";
	std::string DeclarationKind;
	std::string Owner;
	std::string ReflectionKind;
	std::string ReflectionSpecifiers;
	std::string MangledName;
	bool Generated = false;
	bool ConstMethod = false;
	bool Deleted = false;
	bool DefaultConstructor = false;
	bool CopyConstructor = false;
	bool CopyAssignment = false;
	bool BitField = false;
	bool Variadic = false;
	bool TemplateInstantiated = false;
	std::string HeaderPath;
	std::string DefinitionIncludeHeader;
	unsigned Line = 0;
	unsigned Column = 0;
	std::string Access = "none";
	std::string ExportMacro;
	bool Exported = false;
	bool DllLinkage = false;
	bool Inline = false;
	bool Static = false;
	bool Deprecated = false;
	bool Virtual = false;
	bool PureVirtual = false;
	bool PureVirtualKnown = false;
	int RefQualifier = -1;
	int ExceptionSpecification = -1;
	bool Final = false;
	bool FinalDetectionAvailable = false;
	bool TemplateDependent = false;
	std::string ParameterSignature;
	std::string TemplateIdentity;
	std::string OverloadKey;
	std::string Documentation;
	std::string ReflectionPath;
	std::string Usr;
	bool Definition = false;
	std::string PlainProof;
	bool PlainConstructorProven = false;
	struct Type
	{
		std::string Name;
		std::string SourceSpelling;
		long long EnumUnderlyingBytes = 0;
		bool Const = false;
		bool Reference = false;
		bool Pointer = false;
		std::string Ownership = "unknown";
	} Return;
	struct Parameter { std::string Name; Type TypeInfo; };
	std::vector<Parameter> Parameters;
    std::vector<VariableReference> VariableReferences;
};

struct InheritanceEdge
{
	std::string TargetModule;
	std::string DeclaringModule;
	std::string DerivedOwnerModule;
	std::string BaseOwnerModule;
	bool BaseOwnerKnown = false;
	std::string DerivedCanonicalName;
	std::string BaseCanonicalName;
	std::string DerivedUsr;
	std::string BaseUsr;
	std::string HeaderPath;
	unsigned Line = 0;
	unsigned Column = 0;
	std::string Access = "none";
	bool Virtual = false;
	bool VirtualKnown = true;
	bool TemplateDependent = false;
	bool TemplateDependentKnown = true;
	bool Resolved = false;
	bool ResolvedKnown = false;
};

struct TypeFacet
{
	std::string TargetModule;
	std::string DeclaringModule;
	std::string OwnerModule;
	std::string CanonicalName;
	std::string Usr;
	std::string HeaderPath;
	bool Definition = false;
	bool DefinitionKnown = false;
	bool VirtualScanComplete = false;
	bool VirtualScanCompleteKnown = false;
	bool DirectVirtualMethods = false;
	bool DirectVirtualMethodsKnown = false;
	bool SlicingRisk = false;
	bool SlicingRiskKnown = false;
};

std::string ClangString(CXString Value)
{
	const char* Text = clang_getCString(Value);
	std::string Result = Text == nullptr ? std::string() : Text;
	clang_disposeString(Value);
	return Result;
}

std::string Json(const std::string& Value)
{
	std::ostringstream Out;
	Out << '"';
	for (unsigned char Character : Value)
	{
		switch (Character)
		{
		case '"': Out << "\\\""; break;
		case '\\': Out << "\\\\"; break;
		case '\n': Out << "\\n"; break;
		case '\r': Out << "\\r"; break;
		case '\t': Out << "\\t"; break;
		default:
			if (Character < 0x20) { Out << ' '; }
			else { Out << static_cast<char>(Character); }
		}
	}
	Out << '"';
	return Out.str();
}

bool Digest(const std::string& Value)
{
	return Value.size() == 64 && std::all_of(Value.begin(), Value.end(), [](unsigned char C)
	{
		return std::isxdigit(C) != 0;
	});
}

bool SlashCompilerSwitch(const std::string& Value)
{
	if (Value.empty() || Value[0] != '/' || (Value.size() > 1 && Value[1] == '/')) { return false; }
	std::string Spelling = Value.substr(1);
	std::replace(Spelling.begin(), Spelling.end(), '\\', '/');
	if (Spelling.empty() || Spelling.find('/') != std::string::npos) { return false; }
	for (const std::string& Prefix : {std::string("I"), std::string("FI"), std::string("D"), std::string("U"), std::string("std:"), std::string("EH"), std::string("Zc:"), std::string("MD"), std::string("MT"), std::string("LD"), std::string("W"), std::string("w"), std::string("wd"), std::string("we"), std::string("wo"), std::string("O"), std::string("G"), std::string("GR"), std::string("GS"), std::string("GF"), std::string("Gy"), std::string("Gw"), std::string("fp:"), std::string("permissive"), std::string("volatile:"), std::string("sourceDependencies"), std::string("errorReport:"), std::string("clang:"), std::string("imsvc"), std::string("nologo"), std::string("Oi"), std::string("Ob"), std::string("Brepro"), std::string("Ox"), std::string("Ot"), std::string("Z7"), std::string("Zo"), std::string("c"), std::string("P"), std::string("EP"), std::string("showIncludes"), std::string("bigobj"), std::string("utf-8"), std::string("analyze"), std::string("favor:"), std::string("arch:"), std::string("Tc"), std::string("Tp"), std::string("Fo"), std::string("Fe"), std::string("Fd"), std::string("Fa"), std::string("Fp")})
	{
		if (Spelling.rfind(Prefix, 0) == 0) { return true; }
	}
	return false;
}

bool Absolute(const std::string& Value)
{
	if (Value.empty()) { return false; }
	// A clang-cl switch also starts with '/', so use the shared slash-switch
	// vocabulary before classifying a one-component POSIX path such as /tmp.
	if (Value[0] == '\\' || (Value.size() > 1 && Value[0] == '/' && Value[1] == '/')) { return true; }
	std::string Normalized = Value;
	std::replace(Normalized.begin(), Normalized.end(), '\\', '/');
	if (Normalized.size() > 2 && std::isalpha(static_cast<unsigned char>(Normalized[0])) && Normalized[1] == ':') { return true; }
	return Normalized == "/" || (Normalized[0] == '/' && !SlashCompilerSwitch(Normalized));
}

bool LooksLikeOption(const std::string& Value)
{
	return !Value.empty() && (Value[0] == '-' || (Value[0] == '/' && !Absolute(Value)));
}

bool ValidatePchArguments(const std::vector<std::string>& Arguments)
{
	for (size_t Index = 0; Index < Arguments.size(); ++Index)
	{
		const std::string& Argument = Arguments[Index];
		if (Argument.rfind("-include-pch", 0) != 0) { continue; }
		if (Argument == "-include-pch")
		{
			if (Index + 1 >= Arguments.size() || Arguments[Index + 1].empty() || LooksLikeOption(Arguments[Index + 1]) || Arguments[Index + 1][0] == '=') { return false; }
			++Index;
		}
		else if (Argument.rfind("-include-pch=", 0) == 0)
		{
			const std::string Value = Argument.substr(std::string("-include-pch=").size());
			if (Value.empty() || LooksLikeOption(Value) || Value[0] == '=') { return false; }
		}
		else { return false; }
	}
	return true;
}

class PortablePathCache
{
public:
	explicit PortablePathCache(const std::filesystem::path& Root, const std::string& ProjectRoot = "")
	{
		for (const auto& Path : {ProjectRoot, Root.string()})
		{
			if (Path.empty()) continue;
			std::error_code Error;
			const auto Canonical = std::filesystem::weakly_canonical(Path, Error);
			if (!Error) CanonicalRoots.push_back(Canonical);
		}
	}

	std::string ForPath(const std::filesystem::path& Input)
	{
		const auto Cached = Paths.find(Input);
		if (Cached != Paths.end()) { return Cached->second; }

		std::string Value;
		for (const auto& CanonicalRoot : CanonicalRoots)
		{
			std::error_code Error;
			const auto CanonicalInput = std::filesystem::weakly_canonical(Input, Error);
			if (!Error)
			{
				// Match relative(Input, Root): canonicalize the input, then compare it lexically with the cached canonical root.
				const auto Relative = CanonicalInput.lexically_relative(CanonicalRoot);
				if (!Relative.empty() && !Relative.is_absolute())
				{
					Value = Relative.generic_string();
					const std::string Parent = std::string(2, '.');
					if (Value == Parent || Value.rfind(Parent + "/", 0) == 0 || Value.find('\\') != std::string::npos)
					{
						Value.clear();
					}
				}
			}
			if (!Value.empty()) break;
		}
		return Paths.emplace(Input, std::move(Value)).first->second;
	}

	std::string ForFile(CXFile File)
	{
		if (File == nullptr) { return {}; }
		const auto Cached = Files.find(File);
		if (Cached != Files.end()) { return Cached->second; }
		const std::string Value = ForPath(std::filesystem::path(ClangString(clang_getFileName(File))));
		return Files.emplace(File, Value).first->second;
	}

private:
	std::vector<std::filesystem::path> CanonicalRoots;
	std::unordered_map<std::filesystem::path, std::string> Paths;
	std::unordered_map<CXFile, std::string> Files;
};

bool GetOption(int argc, char** argv, int& Index, const char* Name, std::string& Out)
{
	if (std::string(argv[Index]) != Name || Index + 1 >= argc) { return false; }
	Out = argv[++Index];
	return true;
}

bool ParseOptions(int argc, char** argv, Options& Out)
{
	for (int Index = 1; Index < argc; ++Index)
	{
		std::string* Destination = nullptr;
		const char* Names[] = {"--header", "--header-root", "--project-root", "--output", "--module", "--declaring-module", "--engine-profile", "--target", "--platform", "--config", "--engine-provenance", "--ubt-provenance", "--input-digest", "--tool-version", "--tool-sha256", "--compile-command", "--compile-command-digest", "--compile-args-file", "--failure-output"};
		std::string* Destinations[] = {&Out.Header, &Out.HeaderRoot, &Out.ProjectRoot, &Out.Output, &Out.TargetModule, &Out.DeclaringModule, &Out.EngineProfile, &Out.Target, &Out.Platform, &Out.Config, &Out.EngineProvenance, &Out.UbtProvenance, &Out.InputDigest, &Out.ToolVersion, &Out.ToolSha256, &Out.CompileCommand, &Out.CompileCommandDigest, &Out.CompileArgsFile, &Out.FailureOutput};
		for (unsigned Choice = 0; Choice < sizeof(Names) / sizeof(Names[0]); ++Choice)
		{
			if (std::string(argv[Index]) == Names[Choice]) { Destination = Destinations[Choice]; break; }
		}
		if (Destination != nullptr)
		{
			if (Index + 1 >= argc) { return false; }
			*Destination = argv[++Index];
		}
		else if (std::string(argv[Index]) == "--compile-arg" && Index + 1 < argc)
		{
			Out.CompileArgs.emplace_back(argv[++Index]);
		}
		else if (std::string(argv[Index]).rfind("--compile-arg=", 0) == 0)
		{
			Out.CompileArgs.emplace_back(std::string(argv[Index]).substr(14));
		}
		else if (std::string(argv[Index]) == "--compile-match-count" && Index + 1 < argc)
		{
			Out.CompileMatchCount = std::stoi(argv[++Index]);
		}
		else if (GetOption(argc, argv, Index, "--public-probe-include", Out.PublicProbeInclude)) {}
		else if (std::string(argv[Index]) == "--reflected-types-only") { Out.ReflectedTypesOnly = true; }
		else { return false; }
	}
	return !Out.Header.empty() && !Out.HeaderRoot.empty() && !Out.Output.empty()
		&& !Out.TargetModule.empty() && !Out.DeclaringModule.empty() && !Out.EngineProfile.empty() && !Out.Target.empty()
		&& !Out.Platform.empty() && !Out.Config.empty() && !Out.EngineProvenance.empty()
		&& !Out.UbtProvenance.empty() && Digest(Out.InputDigest) && Digest(Out.ToolSha256)
		&& Digest(Out.CompileCommandDigest) && !Out.CompileCommand.empty()
		&& Out.CompileMatchCount == 1
		&& ((!Out.CompileArgs.empty() && Out.CompileArgsFile.empty())
			|| (Out.CompileArgs.empty() && !Out.CompileArgsFile.empty()));
}

bool LoadCompileArgsFile(Options& Out)
{
	if (Out.CompileArgsFile.empty()) { return true; }
	std::ifstream Input(Out.CompileArgsFile, std::ios::binary);
	if (!Input) { return false; }
	std::string Bytes((std::istreambuf_iterator<char>(Input)), std::istreambuf_iterator<char>());
	constexpr size_t MaxBytes = 16 * 1024 * 1024;
	constexpr size_t MaxArguments = 200000;
	if (Bytes.empty() || Bytes.size() > MaxBytes || Bytes.back() != '\0') { return false; }
	size_t Begin = 0;
	while (Begin < Bytes.size())
	{
		const size_t End = Bytes.find('\0', Begin);
		if (End == std::string::npos || End == Begin || Out.CompileArgs.size() >= MaxArguments) { return false; }
		Out.CompileArgs.emplace_back(Bytes.substr(Begin, End - Begin));
		Begin = End + 1;
	}
	return !Out.CompileArgs.empty();
}

Symbol::Type MakeType(CXType Type)
{
	Symbol::Type Result;
	Result.SourceSpelling = ClangString(clang_getTypeSpelling(Type));
	Result.Name = ClangString(clang_getTypeSpelling(clang_getCanonicalType(Type)));
	const CXCursor TypeDeclaration = clang_getTypeDeclaration(Type);
	const CXType CanonicalType = clang_getCanonicalType(Type);
	const CXCursor CanonicalDeclaration = clang_getTypeDeclaration(CanonicalType);
	const bool HasDeclaration = clang_Cursor_isNull(TypeDeclaration) == 0;
	const bool HasCanonicalDeclaration = clang_Cursor_isNull(CanonicalDeclaration) == 0;
	const bool AnonymousDeclaration = HasDeclaration
		&& (clang_Cursor_isAnonymous(TypeDeclaration) != 0 || clang_Cursor_isAnonymousRecordDecl(TypeDeclaration) != 0);
	const bool AnonymousCanonicalDeclaration = HasCanonicalDeclaration
		&& (clang_Cursor_isAnonymous(CanonicalDeclaration) != 0 || clang_Cursor_isAnonymousRecordDecl(CanonicalDeclaration) != 0);
	const bool AnonymousSpelling = Result.Name.find("(unnamed ") != std::string::npos
		|| Result.Name.find(":\\") != std::string::npos || Result.Name.find(":/") != std::string::npos;
	const bool NonPortableAnonymousType = AnonymousSpelling || AnonymousDeclaration || AnonymousCanonicalDeclaration
		|| (!HasDeclaration && !HasCanonicalDeclaration && Result.Name.empty());
	if (NonPortableAnonymousType) { Result.Name = "<anonymous-type>"; Result.SourceSpelling = Result.Name; }
	Result.EnumUnderlyingBytes = CanonicalType.kind == CXType_Enum ? clang_Type_getSizeOf(CanonicalType) : 0;
	Result.Const = clang_isConstQualifiedType(CanonicalType) != 0;
	Result.Pointer = CanonicalType.kind == CXType_Pointer;
	Result.Reference = CanonicalType.kind == CXType_LValueReference || CanonicalType.kind == CXType_RValueReference;
	Result.Ownership = NonPortableAnonymousType || Result.Pointer || Result.Reference ? "unknown" : "value";
	return Result;
}

std::string TypeSignature(const Symbol::Type& Type)
{
	std::string Name = Type.Name;
	const bool ByValue = !Type.Pointer && !Type.Reference;
	if (ByValue)
	{
		while (Name.rfind("const ", 0) == 0 || Name.rfind("volatile ", 0) == 0)
			Name.erase(0, Name.rfind("const ", 0) == 0 ? 6 : 9);
	}
	return Name + "{c=" + (!ByValue && Type.Const ? "1" : "0") + ",r=" + (Type.Reference ? "1" : "0")
		+ ",p=" + (Type.Pointer ? "1" : "0") + ",o=" + Type.Ownership + "}";
}

std::string ParameterSignature(const Symbol& SymbolValue)
{
	std::string Result = TypeSignature(SymbolValue.Return) + "(";
	for (size_t Index = 0; Index < SymbolValue.Parameters.size(); ++Index)
	{
		if (Index != 0) { Result += ","; }
		Result += TypeSignature(SymbolValue.Parameters[Index].TypeInfo);
	}
	Result += ")";
	if (SymbolValue.ConstMethod) { Result += " const"; }
	if (!SymbolValue.TemplateIdentity.empty()) { Result += " template[" + SymbolValue.TemplateIdentity + "]"; }
	return Result;
}

bool HasAnonymousScope(CXCursor Cursor)
{
	for (CXCursor Current = Cursor; clang_Cursor_isNull(Current) == 0 && clang_getCursorKind(Current) != CXCursor_TranslationUnit;)
	{
		if (clang_Cursor_isAnonymous(Current) != 0 || clang_Cursor_isAnonymousRecordDecl(Current) != 0) { return true; }
		const CXCursor Parent = clang_getCursorSemanticParent(Current);
		if (clang_Cursor_isNull(Parent) != 0 || clang_equalCursors(Current, Parent) != 0) { break; }
		Current = Parent;
	}
	return false;
}

std::string Access(CXCursor Cursor)
{
	switch (clang_getCXXAccessSpecifier(Cursor))
	{
	case CX_CXXPublic: return "public";
	case CX_CXXProtected: return "protected";
	case CX_CXXPrivate: return "private";
	default: return "none";
	}
}

bool PortableIdentity(const std::string& Value)
{
	if (Value.empty() || Value.find('\\') != std::string::npos || Value.find('/') != std::string::npos
		|| Value.find('\n') != std::string::npos || Value.find('\r') != std::string::npos)
	{
		return false;
	}
	return !(Value.size() > 2 && std::isalpha(static_cast<unsigned char>(Value[0])) && Value[1] == ':');
}

bool IsInteresting(CXCursorKind Kind)
{
	return Kind == CXCursor_StructDecl || Kind == CXCursor_ClassDecl
		|| Kind == CXCursor_EnumDecl || Kind == CXCursor_FunctionDecl
		|| Kind == CXCursor_CXXMethod || Kind == CXCursor_FieldDecl
		|| Kind == CXCursor_FunctionTemplate || Kind == CXCursor_ClassTemplate
		|| Kind == CXCursor_Constructor || Kind == CXCursor_Destructor
		|| Kind == CXCursor_ConversionFunction || Kind == CXCursor_VarDecl
		|| Kind == CXCursor_EnumConstantDecl || Kind == CXCursor_TypedefDecl || Kind == CXCursor_TypeAliasDecl
		|| Kind == CXCursor_ClassTemplatePartialSpecialization;
}

struct CursorAttributes
{
	bool Final = false;
	bool DllLinkage = false;
};

CXChildVisitResult DetectAttributes(CXCursor Cursor, CXCursor Parent, CXClientData Data)
{
	(void)Parent;
	auto& Attributes = *static_cast<CursorAttributes*>(Data);
	const CXCursorKind Kind = clang_getCursorKind(Cursor);
	if (Kind == CXCursor_DLLImport || Kind == CXCursor_DLLExport) { Attributes.DllLinkage = true; }
#if defined(CINDEX_VERSION_MINOR) && CINDEX_VERSION_MINOR >= 50
	if (Kind == CXCursor_CXXFinalAttr)
	{
		Attributes.Final = true;
	}
#endif
	return CXChildVisit_Continue;
}

struct WalkContext
{
	const Options* Options;
	std::vector<Symbol>* Symbols;
	std::vector<InheritanceEdge>* InheritanceEdges;
	std::vector<TypeFacet>* TypeFacets;
	bool InvalidInheritanceEdge = false;
	PortablePathCache& Paths;
	std::string RequestedHeader;
	struct ReflectionMacro { std::string Name; unsigned Begin; unsigned End; };
	std::vector<ReflectionMacro> ReflectionMacros;
	std::vector<unsigned> ApiMacroExpansions;
	std::string HeaderContents;
	CXFile RequestedFile = nullptr;
	std::vector<std::string> ContinuationHeaders;
	std::vector<CXFile> ContinuationFiles;
	std::string ModuleApiMacroToken;
};

std::string ModuleApiMacro(CXCursor Cursor, const WalkContext& Context)
{
	CXFile StartFile = nullptr, EndFile = nullptr;
	unsigned StartOffset = 0, EndOffset = 0;
	clang_getExpansionLocation(clang_getRangeStart(clang_getCursorExtent(Cursor)), &StartFile, nullptr, nullptr, &StartOffset);
	clang_getExpansionLocation(clang_getCursorLocation(Cursor), &EndFile, nullptr, nullptr, &EndOffset);
	if (StartFile == nullptr || EndFile == nullptr || clang_File_isEqual(StartFile, EndFile) == 0
		|| EndOffset < StartOffset || EndOffset > Context.HeaderContents.size()) { return {}; }
	const std::string Prefix = Context.HeaderContents.substr(StartOffset, EndOffset - StartOffset);
	if (std::any_of(Context.ApiMacroExpansions.begin(), Context.ApiMacroExpansions.end(),
		[StartOffset, EndOffset](unsigned Offset) { return Offset >= StartOffset && Offset < EndOffset; }))
	{
		return Context.ModuleApiMacroToken;
	}
	const size_t Position = Prefix.find(Context.ModuleApiMacroToken);
	if (Position == std::string::npos) { return {}; }
	const auto IsIdentifierCharacter = [](unsigned char Character)
	{
		return std::isalnum(Character) != 0 || Character == '_';
	};
	if ((Position != 0 && IsIdentifierCharacter(static_cast<unsigned char>(Prefix[Position - 1])))
		|| (Position + Context.ModuleApiMacroToken.size() < Prefix.size()
			&& IsIdentifierCharacter(static_cast<unsigned char>(Prefix[Position + Context.ModuleApiMacroToken.size()]))))
	{
		return {};
	}
	return Context.ModuleApiMacroToken;
}

struct InclusionContext
{
	std::filesystem::path Root;
	PortablePathCache& Paths;
	std::vector<std::string> Headers;
	std::string RequestedHeader;
	std::vector<std::string> Continuations;
	std::vector<CXFile> ContinuationFiles;
};

void VisitInclusion(CXFile File, CXSourceLocation* Stack, unsigned Depth, CXClientData Data)
{
	auto& Context = *static_cast<InclusionContext*>(Data);
	const std::string Path = Context.Paths.ForFile(File);
	if (!Path.empty() && (Path.size() >= 2 && (Path.substr(Path.size() - 2) == ".h"
		|| (Path.size() >= 4 && (Path.substr(Path.size() - 4) == ".hpp"
		|| Path.substr(Path.size() - 4) == ".inl")))))
	{
		Context.Headers.push_back(Path);
	}
	if (Path.empty() || Depth == 0) return;
	CXFile ParentFile = nullptr;
	unsigned Line = 0;
	clang_getExpansionLocation(Stack[0], &ParentFile, &Line, nullptr, nullptr);
	const std::string Parent = Context.Paths.ForFile(ParentFile);
	if (Parent != Context.RequestedHeader
		&& std::find(Context.Continuations.begin(), Context.Continuations.end(), Parent) == Context.Continuations.end()) return;
	std::ifstream Stream(Context.Root / Parent);
	std::string Text;
	for (unsigned Index = 0; Index < Line && std::getline(Stream, Text); ++Index) {}
	if ((Path.size() >= 4 && Path.substr(Path.size() - 4) == ".inl")
		|| Text.find("IWYU pragma: export") != std::string::npos)
	{
		Context.Continuations.push_back(Path);
		Context.ContinuationFiles.push_back(File);
	}
}

CXChildVisitResult VisitReflectionMacros(CXCursor Cursor, CXCursor, CXClientData Data)
{
	auto& Context = *static_cast<WalkContext*>(Data);
	if (clang_getCursorKind(Cursor) != CXCursor_MacroExpansion) { return CXChildVisit_Continue; }
	const std::string Name = ClangString(clang_getCursorSpelling(Cursor));
	CXFile File = nullptr;
	unsigned Begin = 0, End = 0;
	clang_getExpansionLocation(clang_getRangeStart(clang_getCursorExtent(Cursor)), &File, nullptr, nullptr, &Begin);
	const bool RequestedFile = File != nullptr && Context.RequestedFile != nullptr
		&& clang_File_isEqual(File, Context.RequestedFile) != 0;
	if (File == nullptr || (!RequestedFile && Context.Paths.ForFile(File) != Context.RequestedHeader))
	{
		return CXChildVisit_Continue;
	}
	const CXCursor Definition = clang_getCursorReferenced(Cursor);
	if (!clang_Cursor_isNull(Definition))
	{
		const CXTranslationUnit TU = clang_Cursor_getTranslationUnit(Cursor);
		CXToken* Tokens = nullptr;
		unsigned Count = 0;
		clang_tokenize(TU, clang_getCursorExtent(Definition), &Tokens, &Count);
		if (Count == 2 && ClangString(clang_getTokenSpelling(TU, Tokens[1])) == Context.ModuleApiMacroToken)
		{
			Context.ApiMacroExpansions.push_back(Begin);
		}
		clang_disposeTokens(TU, Tokens, Count);
	}
	if (Name != "UCLASS" && Name != "USTRUCT" && Name != "UINTERFACE" && Name != "UENUM"
		&& Name != "UFUNCTION" && Name != "UPROPERTY") { return CXChildVisit_Continue; }
	clang_getExpansionLocation(clang_getRangeEnd(clang_getCursorExtent(Cursor)), nullptr, nullptr, nullptr, &End);
	Context.ReflectionMacros.push_back({Name, Begin, End});
	return CXChildVisit_Continue;
}

std::string ReflectionKind(CXCursor Cursor, const WalkContext& Context)
{
	unsigned Offset = 0;
	clang_getExpansionLocation(clang_getCursorLocation(Cursor), nullptr, nullptr, nullptr, &Offset);
	const WalkContext::ReflectionMacro* Previous = nullptr;
	for (const auto& Macro : Context.ReflectionMacros)
	{
		if (Macro.End <= Offset && (Previous == nullptr || Macro.End > Previous->End)) { Previous = &Macro; }
	}
	if (Previous == nullptr || Offset > Context.HeaderContents.size()) { return {}; }
	// Tokens between an active UHT annotation and its declaration cannot cross
	// a declaration/body boundary. Tokenization excludes comments and strings.
	const CXTranslationUnit TU = clang_Cursor_getTranslationUnit(Cursor);
	CXFile File = nullptr;
	clang_getExpansionLocation(clang_getCursorLocation(Cursor), &File, nullptr, nullptr, nullptr);
	CXToken* Tokens = nullptr;
	unsigned Count = 0;
	clang_tokenize(TU, clang_getRange(clang_getLocationForOffset(TU, File, Previous->End),
		clang_getLocationForOffset(TU, File, Offset)), &Tokens, &Count);
	bool Boundary = false;
	for (unsigned Index = 0; Index < Count; ++Index)
	{
		if (clang_getTokenKind(Tokens[Index]) != CXToken_Punctuation) { continue; }
		const std::string Token = ClangString(clang_getTokenSpelling(TU, Tokens[Index]));
		Boundary |= Token == ";" || Token == "{" || Token == "}";
	}
	clang_disposeTokens(TU, Tokens, Count);
	if (Boundary) { return {}; }
	const CXCursorKind Kind = clang_getCursorKind(Cursor);
	const std::string& Name = Previous->Name;
	if ((Name == "UCLASS" || Name == "USTRUCT" || Name == "UINTERFACE")
		&& (Kind == CXCursor_ClassDecl || Kind == CXCursor_StructDecl)) { return Name; }
	if (Name == "UENUM" && Kind == CXCursor_EnumDecl) { return Name; }
	if (Name == "UFUNCTION" && Kind == CXCursor_CXXMethod) { return Name; }
	if (Name == "UPROPERTY" && Kind == CXCursor_FieldDecl) { return Name; }
	return {};
}

std::string HeaderReflectionPath(CXCursor Cursor, const WalkContext& Context, const std::string& Kind)
{
	if (Kind.empty()) { return {}; }
	std::string Name = ClangString(clang_getCursorSpelling(Cursor));
	if (Kind == "UFUNCTION" || Kind == "UPROPERTY")
	{
		const CXCursor Owner = clang_getCursorSemanticParent(Cursor);
		const std::string Parent = HeaderReflectionPath(Owner, Context, ReflectionKind(Owner, Context));
		return Parent.empty() ? std::string() : Parent + ":" + Name;
	}
	if (Kind != "UENUM" && Name.size() > 1 && (Name[0] == 'U' || Name[0] == 'A' || Name[0] == 'F')) { Name.erase(0, 1); }
	return "/Script/" + Context.Options->DeclaringModule + "." + Name;
}

struct TypeScan
{
	CXCursor Root;
	bool DirectVirtualMethods = false;
};

CXChildVisitResult ScanDirectVirtual(CXCursor Cursor, CXCursor Parent, CXClientData Data)
{
	(void)Parent;
	auto& Scan = *static_cast<TypeScan*>(Data);
	const CXCursorKind Kind = clang_getCursorKind(Cursor);
	const CXCursor ParentCursor = clang_getCursorSemanticParent(Cursor);
	if (clang_equalCursors(ParentCursor, Scan.Root) != 0
		&& Kind == CXCursor_CXXMethod && clang_CXXMethod_isVirtual(Cursor) != 0)
	{
		Scan.DirectVirtualMethods = true;
	}
	return CXChildVisit_Continue;
}

std::string QualifiedName(CXCursor Cursor)
{
	std::vector<std::string> Parts;
	bool First = true;
	for (CXCursor Current = Cursor; clang_Cursor_isNull(Current) == 0 && clang_getCursorKind(Current) != CXCursor_TranslationUnit;)
	{
		const CXCursorKind Kind = clang_getCursorKind(Current);
		const bool ScopeKind = Kind == CXCursor_Namespace || Kind == CXCursor_StructDecl || Kind == CXCursor_ClassDecl
			|| Kind == CXCursor_UnionDecl || Kind == CXCursor_EnumDecl || Kind == CXCursor_ClassTemplate
			|| Kind == CXCursor_ClassTemplatePartialSpecialization;
		if (!First && !ScopeKind) { break; }
		const bool Specialization = (Kind == CXCursor_ClassDecl || Kind == CXCursor_StructDecl
			|| Kind == CXCursor_ClassTemplatePartialSpecialization)
			&& clang_Cursor_isNull(clang_getSpecializedCursorTemplate(Current)) == 0;
		const std::string Name = Kind == CXCursor_ConversionFunction
			? "operator " + MakeType(clang_getResultType(clang_getCursorType(Current))).Name
			: ClangString(Specialization ? clang_getCursorDisplayName(Current) : clang_getCursorSpelling(Current));
		if (!Name.empty() && Name != "(anonymous namespace)") { Parts.push_back(Name); }
		First = false;
		const CXCursor Parent = clang_getCursorSemanticParent(Current);
		if (clang_Cursor_isNull(Parent) != 0 || clang_equalCursors(Current, Parent) != 0) { break; }
		Current = Parent;
	}
	std::reverse(Parts.begin(), Parts.end());
	std::ostringstream Out;
	for (size_t Index = 0; Index < Parts.size(); ++Index) { if (Index != 0) Out << "::"; Out << Parts[Index]; }
	return Out.str();
}

// Keep declaration identity even for dependencies outside the selected header.
// Sema, rather than source spelling, distinguishes globals/statics from locals,
// instance fields, macro expansions and identically named namespace members.
struct VariableReferenceScan
{
    WalkContext* Context;
    std::map<std::string, VariableReference> References;
};
CXChildVisitResult VisitVariableReference(CXCursor Cursor, CXCursor, CXClientData Data)
{
    auto& Scan = *static_cast<VariableReferenceScan*>(Data);
    const auto Kind = clang_getCursorKind(Cursor);
    if (Kind == CXCursor_DeclRefExpr || Kind == CXCursor_MemberRefExpr) {
        const CXCursor Target = clang_getCursorReferenced(Cursor);
        if (clang_getCursorKind(Target) == CXCursor_VarDecl
            && (clang_getCursorLinkage(Target) == CXLinkage_External
                || clang_getCursorLinkage(Target) == CXLinkage_UniqueExternal)) {
            VariableReference Reference;
            Reference.CanonicalName = QualifiedName(Target);
            Reference.MangledName = ClangString(clang_Cursor_getMangling(Target));
            CXFile File = nullptr;
            clang_getExpansionLocation(clang_getCursorLocation(Target), &File, nullptr, nullptr, nullptr);
            Reference.HeaderPath = Scan.Context->Paths.ForFile(File);
            const std::string Key = Reference.CanonicalName + "|" + Reference.MangledName;
            Scan.References.emplace(Key, std::move(Reference));
        }
    }
    return CXChildVisit_Recurse;
}

CXChildVisitResult Visit(CXCursor Cursor, CXCursor Parent, CXClientData Data)
{
	auto& Context = *static_cast<WalkContext*>(Data);
	const CXCursorKind Kind = clang_getCursorKind(Cursor);
	// Function bodies and lambdas contain local variables/types, not header API.
	// Reaching their VarDecl nodes otherwise aliases unrelated local spellings.
	if (Kind == CXCursor_CompoundStmt || Kind == CXCursor_LambdaExpr) { return CXChildVisit_Continue; }
	CXFile CursorFile = nullptr;
	clang_getExpansionLocation(clang_getCursorLocation(Cursor), &CursorFile, nullptr, nullptr, nullptr);
	const bool RequestedFile = CursorFile != nullptr && Context.RequestedFile != nullptr
		&& clang_File_isEqual(CursorFile, Context.RequestedFile) != 0;
	bool Continuation = false;
	if (CursorFile != nullptr && Context.RequestedFile != nullptr)
	{
		for (CXFile ContinuationFile : Context.ContinuationFiles)
		{
			if (clang_File_isEqual(CursorFile, ContinuationFile) != 0)
			{
				Continuation = true;
				break;
			}
		}
	}
	else if (CursorFile != nullptr && Context.RequestedFile == nullptr)
	{
		const std::string CursorHeader = Context.Paths.ForFile(CursorFile);
		Continuation = std::find(Context.ContinuationHeaders.begin(), Context.ContinuationHeaders.end(), CursorHeader)
			!= Context.ContinuationHeaders.end();
	}
	if (CursorFile != nullptr && Context.RequestedFile != nullptr && !RequestedFile && !Continuation)
	{
		return CXChildVisit_Continue;
	}
	// Continuations supply real type definitions, not additional callable API.
	if (Continuation && Kind != CXCursor_ClassDecl && Kind != CXCursor_StructDecl && Kind != CXCursor_EnumDecl
		&& Kind != CXCursor_Namespace && Kind != CXCursor_LinkageSpec) return CXChildVisit_Continue;
	if (Kind == CXCursor_CXXBaseSpecifier && Context.InheritanceEdges != nullptr && !HasAnonymousScope(Parent)
		&& clang_Location_isInSystemHeader(clang_getCursorLocation(Cursor)) == 0)
	{
		CXFile File = nullptr;
		unsigned Line = 0, Column = 0, Offset = 0;
		clang_getExpansionLocation(clang_getCursorLocation(Cursor), &File, &Line, &Column, &Offset);
		const std::string HeaderPath = Context.Paths.ForFile(File);
		if (HeaderPath == Context.RequestedHeader)
		{
			InheritanceEdge Edge;
			Edge.TargetModule = Context.Options->TargetModule;
			Edge.DeclaringModule = Context.Options->DeclaringModule;
			Edge.DerivedOwnerModule = Context.Options->DeclaringModule;
			// The helper has no global owner registry. Unknown is explicit and
			// never means that a base belongs to the declaring module.
			Edge.BaseOwnerKnown = false;
			Edge.HeaderPath = HeaderPath;
			Edge.Line = Line;
			Edge.Column = Column;
			Edge.Access = Access(Cursor);
			Edge.Virtual = clang_isVirtualBase(Cursor) != 0;
			const CXCursor DerivedCursor = clang_getCanonicalCursor(Parent);
			Edge.DerivedCanonicalName = QualifiedName(DerivedCursor);
			Edge.DerivedUsr = ClangString(clang_getCursorUSR(DerivedCursor));
			const CXType BaseType = clang_getCanonicalType(clang_getCursorType(Cursor));
			const CXCursor BaseDeclaration = clang_getTypeDeclaration(BaseType);
			const bool HasBaseDeclaration = clang_Cursor_isNull(BaseDeclaration) == 0;
			if (HasBaseDeclaration)
			{
				const CXCursor CanonicalBaseDeclaration = clang_getCanonicalCursor(BaseDeclaration);
				Edge.BaseCanonicalName = QualifiedName(CanonicalBaseDeclaration);
				Edge.BaseUsr = ClangString(clang_getCursorUSR(CanonicalBaseDeclaration));
			}
			if (Edge.BaseCanonicalName.empty())
			{
				Edge.BaseCanonicalName = ClangString(clang_getTypeSpelling(BaseType));
			}
			const CXCursorKind DerivedKind = clang_getCursorKind(Parent);
			const bool DerivedIsTemplate = DerivedKind == CXCursor_ClassTemplate
				|| DerivedKind == CXCursor_ClassTemplatePartialSpecialization;
			const std::string BaseSpelling = ClangString(clang_getTypeSpelling(BaseType));
			const CXCursorKind BaseKind = HasBaseDeclaration ? clang_getCursorKind(BaseDeclaration) : CXCursor_UnexposedDecl;
			const CXCursor SpecializedTemplate = HasBaseDeclaration
				? clang_getSpecializedCursorTemplate(BaseDeclaration) : clang_getNullCursor();
			const bool BaseIsTemplate = BaseKind == CXCursor_ClassTemplate
				|| BaseKind == CXCursor_ClassTemplatePartialSpecialization
				|| clang_Cursor_isNull(SpecializedTemplate) == 0
				|| BaseSpelling.find('<') != std::string::npos;
			Edge.TemplateDependent = BaseType.kind == CXType_Dependent
				|| (BaseType.kind == CXType_Unexposed && !HasBaseDeclaration)
				|| BaseIsTemplate || (DerivedIsTemplate && BaseSpelling.find('<') != std::string::npos);
			Edge.TemplateDependentKnown = true;
			const CXCursor BaseDefinition = HasBaseDeclaration ? clang_getCursorDefinition(BaseDeclaration) : clang_getNullCursor();
			const bool HasBaseDefinition = HasBaseDeclaration && (clang_isCursorDefinition(BaseDeclaration) != 0
				|| clang_Cursor_isNull(BaseDefinition) == 0);
			// A definition cursor proves resolution; template dependence proves a
			// known negative. A declaration without either is not enough to infer
			// the state across translation units, so retain explicit unknownness.
			Edge.ResolvedKnown = HasBaseDefinition || Edge.TemplateDependent;
			Edge.Resolved = Edge.ResolvedKnown && HasBaseDefinition && !Edge.BaseCanonicalName.empty() && !Edge.TemplateDependent;
			if (!PortableIdentity(Edge.DerivedCanonicalName) || !PortableIdentity(Edge.BaseCanonicalName)
				|| Edge.DerivedCanonicalName.find("(unnamed") != std::string::npos
				|| Edge.BaseCanonicalName.find("(unnamed") != std::string::npos
				|| Edge.Line == 0 || Edge.Column == 0)
			{
				std::cerr << "base specifier has incomplete canonical identity or location\n";
				Context.InvalidInheritanceEdge = true;
				return CXChildVisit_Continue;
			}
			Context.InheritanceEdges->push_back(std::move(Edge));
		}
	}
	if (Context.TypeFacets != nullptr && !HasAnonymousScope(Cursor) && (Kind == CXCursor_StructDecl || Kind == CXCursor_ClassDecl
		|| Kind == CXCursor_ClassTemplate || Kind == CXCursor_ClassTemplatePartialSpecialization)
		&& clang_Location_isInSystemHeader(clang_getCursorLocation(Cursor)) == 0)
	{
		CXFile File = nullptr;
		unsigned Line = 0, Column = 0, Offset = 0;
		clang_getExpansionLocation(clang_getCursorLocation(Cursor), &File, &Line, &Column, &Offset);
		const std::string HeaderPath = Context.Paths.ForFile(File);
		if (HeaderPath == Context.RequestedHeader)
		{
			TypeFacet Facet;
			Facet.TargetModule = Context.Options->TargetModule;
			Facet.DeclaringModule = Context.Options->DeclaringModule;
			Facet.OwnerModule = Context.Options->DeclaringModule;
			const CXCursor CanonicalCursor = clang_getCanonicalCursor(Cursor);
			Facet.CanonicalName = QualifiedName(CanonicalCursor);
			Facet.Usr = ClangString(clang_getCursorUSR(CanonicalCursor));
			Facet.HeaderPath = HeaderPath;
			Facet.Definition = clang_isCursorDefinition(Cursor) != 0;
			Facet.DefinitionKnown = true;
			TypeScan Scan{Cursor};
			const unsigned ScanResult = clang_visitChildren(Cursor, ScanDirectVirtual, &Scan);
			// A declaration, including one whose definition state is incomplete,
			// cannot carry scan facts.  Keeping every scan component unknown and
			// false prevents a partial cursor walk from being treated as evidence.
			if (Facet.Definition)
			{
				Facet.VirtualScanComplete = ScanResult == 0;
				Facet.VirtualScanCompleteKnown = true;
				Facet.DirectVirtualMethods = Scan.DirectVirtualMethods;
				Facet.DirectVirtualMethodsKnown = Facet.VirtualScanComplete;
				Facet.SlicingRisk = Facet.DirectVirtualMethods;
				Facet.SlicingRiskKnown = Facet.VirtualScanComplete;
			}
			if (Facet.CanonicalName.empty() || !PortableIdentity(Facet.CanonicalName))
			{
				Context.InvalidInheritanceEdge = true;
			}
			else { Context.TypeFacets->push_back(std::move(Facet)); }
		}
	}
	if (IsInteresting(Kind) && !HasAnonymousScope(Cursor) && clang_Location_isInSystemHeader(clang_getCursorLocation(Cursor)) == 0)
	{
		CXFile File = nullptr;
		unsigned Line = 0, Column = 0, Offset = 0;
		clang_getExpansionLocation(clang_getCursorLocation(Cursor), &File, &Line, &Column, &Offset);
		const std::string HeaderPath = Context.Paths.ForFile(File);
		if (HeaderPath == Context.RequestedHeader || Continuation)
		{
			Symbol Result;
			Result.TargetModule = Context.Options->TargetModule;
			Result.DeclaringModule = Context.Options->DeclaringModule;
			Result.CanonicalName = QualifiedName(Cursor);
			Result.DeclarationKind = ClangString(clang_getCursorKindSpelling(Kind));
			if (Kind == CXCursor_Constructor) { Result.DeclarationKind = "Constructor"; Result.DefaultConstructor = clang_CXXConstructor_isDefaultConstructor(Cursor) != 0; Result.CopyConstructor = clang_CXXConstructor_isCopyConstructor(Cursor) != 0; }
			if (Kind == CXCursor_Destructor) { Result.DeclarationKind = "Destructor"; }
			Result.Owner = QualifiedName(clang_getCursorSemanticParent(Cursor));
			Result.HeaderPath = HeaderPath;
			if (Continuation) Result.DefinitionIncludeHeader = Context.RequestedHeader;
			Result.Line = Line;
			Result.Column = Column;
			// Namespace/global functions have no C++ access specifier but are
			// public API when they are declared in the selected public header.
			Result.Access = Access(Cursor);
			if (Result.Access == "none") { Result.Access = "public"; }
			CursorAttributes Attributes;
			clang_visitChildren(Cursor, DetectAttributes, &Attributes);
			Result.DllLinkage = Attributes.DllLinkage;
			bool DirectOwner = true;
			for (CXCursor Owner = clang_getCursorSemanticParent(Cursor);
				clang_Cursor_isNull(Owner) == 0 && clang_getCursorKind(Owner) != CXCursor_TranslationUnit;
				Owner = clang_getCursorSemanticParent(Owner))
			{
				const std::string OwnerAccess = Access(Owner);
				if (OwnerAccess == "private" || OwnerAccess == "protected") { Result.Access = OwnerAccess; }
				const auto OwnerKind = clang_getCursorKind(Owner);
				Result.TemplateDependent |= OwnerKind == CXCursor_ClassTemplate || OwnerKind == CXCursor_ClassTemplatePartialSpecialization;
				const bool Member = Kind == CXCursor_CXXMethod || Kind == CXCursor_Constructor || Kind == CXCursor_Destructor
					|| Kind == CXCursor_ConversionFunction || Kind == CXCursor_FieldDecl || Kind == CXCursor_VarDecl
					|| Kind == CXCursor_FunctionTemplate;
				if (DirectOwner && Member) { Result.ExportMacro = ModuleApiMacro(Owner, Context); }
				DirectOwner = false;
			}
			if (Result.ExportMacro.empty()) { Result.ExportMacro = ModuleApiMacro(Cursor, Context); }
			Result.Exported = !Result.ExportMacro.empty();
			Result.Deprecated = clang_getCursorAvailability(Cursor) == CXAvailability_Deprecated;
			Result.Inline = clang_Cursor_isFunctionInlined(Cursor) != 0;
			Result.CopyAssignment = Kind == CXCursor_CXXMethod && clang_CXXMethod_isCopyAssignmentOperator(Cursor) != 0;
			Result.Static = (Kind == CXCursor_CXXMethod && clang_CXXMethod_isStatic(Cursor) != 0) || Kind == CXCursor_VarDecl;
			Result.Virtual = Kind == CXCursor_CXXMethod && clang_CXXMethod_isVirtual(Cursor) != 0;
			Result.PureVirtualKnown = Kind == CXCursor_CXXMethod;
			Result.PureVirtual = Result.PureVirtualKnown && clang_CXXMethod_isPureVirtual(Cursor) != 0;
			if (Kind == CXCursor_CXXMethod)
			{
				Result.RefQualifier = static_cast<int>(clang_Type_getCXXRefQualifier(clang_getCursorType(Cursor)));
				Result.ExceptionSpecification = clang_getCursorExceptionSpecificationType(Cursor);
			}
			Result.ConstMethod = (Kind == CXCursor_CXXMethod || Kind == CXCursor_ConversionFunction || Kind == CXCursor_FunctionTemplate)
				&& clang_CXXMethod_isConst(Cursor) != 0;
			if (Kind == CXCursor_FunctionTemplate)
			{
				const std::string FunctionType = ClangString(clang_getTypeSpelling(clang_getCursorType(Cursor)));
				const size_t Close = FunctionType.rfind(')');
				if (Close != std::string::npos) { Result.ConstMethod |= FunctionType.substr(Close + 1).find("const") != std::string::npos; }
			}
			Result.BitField = Kind == CXCursor_FieldDecl && clang_Cursor_isBitField(Cursor) != 0;
			Result.Variadic = clang_Cursor_isVariadic(Cursor) != 0;
#if defined(CINDEX_VERSION_MINOR) && CINDEX_VERSION_MINOR >= 64
			Result.Deleted = clang_CXXMethod_isDeleted(Cursor) != 0;
#endif
			Result.Final = Attributes.Final;
#if defined(CINDEX_VERSION_MINOR) && CINDEX_VERSION_MINOR >= 50
			Result.FinalDetectionAvailable = true;
#endif
			Result.TemplateDependent |= Kind == CXCursor_FunctionTemplate || Kind == CXCursor_ClassTemplate
				|| Kind == CXCursor_ClassTemplatePartialSpecialization;
			// Dependent declarations have no concrete linkage symbol. In particular,
			// libclang's MS ABI mangler can dereference an unresolved member-pointer
			// class in a partial specialization's static data member.
			if (!Result.TemplateDependent) { Result.MangledName = ClangString(clang_Cursor_getMangling(Cursor)); }
			Result.Documentation = ClangString(clang_Cursor_getRawCommentText(Cursor));
			Result.ReflectionKind = ReflectionKind(Cursor, Context);
			if (Result.ReflectionKind == "UPROPERTY")
			{
				const WalkContext::ReflectionMacro* Previous = nullptr;
				for (const auto& Macro : Context.ReflectionMacros)
				{
					if (Macro.Name == "UPROPERTY" && Macro.End <= Offset
						&& (Previous == nullptr || Macro.End > Previous->End)) { Previous = &Macro; }
				}
				if (Previous != nullptr)
				{
					Result.ReflectionSpecifiers = Context.HeaderContents.substr(Previous->Begin, Previous->End - Previous->Begin);
				}
			}
			Result.ReflectionPath = HeaderReflectionPath(Cursor, Context, Result.ReflectionKind);
			CXFile SpellingFile = nullptr;
			clang_getSpellingLocation(clang_getCursorLocation(Cursor), &SpellingFile, nullptr, nullptr, nullptr);
			const std::string SpellingPath = SpellingFile == nullptr ? std::string() : ClangString(clang_getFileName(SpellingFile));
			Result.Generated = SpellingPath.find(".generated.h") != std::string::npos;
			if (Kind == CXCursor_CXXMethod && Result.Virtual)
			{
				const std::string MethodName = ClangString(clang_getCursorSpelling(Cursor));
				const bool PlainIdentifier = !MethodName.empty()
                    && (std::isalpha(static_cast<unsigned char>(MethodName[0])) || MethodName[0] == '_')
                    && std::all_of(MethodName.begin(), MethodName.end(), [](unsigned char C) { return std::isalnum(C) || C == '_'; });
                if (PlainIdentifier) { Result.Generated |= Context.HeaderContents.compare(Offset, MethodName.size(), MethodName) != 0; }
			}
            if (!Result.TemplateDependent && (Kind == CXCursor_FunctionDecl || Kind == CXCursor_CXXMethod
                || Kind == CXCursor_Constructor || Kind == CXCursor_Destructor || Kind == CXCursor_ConversionFunction
                || Kind == CXCursor_FieldDecl || Kind == CXCursor_VarDecl)) {
                VariableReferenceScan Scan{&Context, {}};
                clang_visitChildren(Cursor, VisitVariableReference, &Scan);
                for (const auto& Entry : Scan.References) Result.VariableReferences.push_back(Entry.second);
            }
			Result.Usr = ClangString(clang_getCursorUSR(Cursor));
			Result.Definition = clang_isCursorDefinition(Cursor) != 0;
			const CXCursorKind SemanticParentKind = clang_getCursorKind(clang_getCursorSemanticParent(Cursor));
			const bool MemberFunctionTemplate = Kind == CXCursor_FunctionTemplate
				&& (SemanticParentKind == CXCursor_StructDecl || SemanticParentKind == CXCursor_ClassDecl || SemanticParentKind == CXCursor_ClassTemplate);
			Result.Kind = Kind == CXCursor_FunctionDecl || (Kind == CXCursor_FunctionTemplate && !MemberFunctionTemplate)
				? "function" : Kind == CXCursor_CXXMethod || MemberFunctionTemplate || Kind == CXCursor_Constructor
				|| Kind == CXCursor_Destructor || Kind == CXCursor_ConversionFunction ? "method"
				: Kind == CXCursor_FieldDecl || Kind == CXCursor_VarDecl || Kind == CXCursor_EnumConstantDecl ? "data-member" : "type";
			if (Result.Kind == "function" || Result.Kind == "method")
			{
				Result.Return = MakeType(clang_getResultType(clang_getCursorType(Cursor)));
				if (Kind == CXCursor_Constructor || Kind == CXCursor_Destructor) { Result.Return.Name = "void"; Result.Return.Ownership = "value"; }
				const int ArgumentCount = clang_Cursor_getNumArguments(Cursor);
				for (int Argument = 0; Argument < ArgumentCount; ++Argument)
				{
					CXCursor ArgumentCursor = clang_Cursor_getArgument(Cursor, Argument);
					Symbol::Parameter Parameter;
					Parameter.Name = ClangString(clang_getCursorSpelling(ArgumentCursor));
					if (Parameter.Name.empty()) { Parameter.Name = "arg" + std::to_string(Argument); }
					Parameter.TypeInfo = MakeType(clang_getCursorType(ArgumentCursor));
					const CXType FormalType = clang_getArgType(clang_getCanonicalType(clang_getCursorType(Cursor)), Argument);
					if (FormalType.kind != CXType_Invalid)
					{
						const std::string SourceSpelling = Parameter.TypeInfo.SourceSpelling;
						Parameter.TypeInfo = MakeType(FormalType);
						Parameter.TypeInfo.SourceSpelling = SourceSpelling;
					}
					Result.Parameters.push_back(std::move(Parameter));
				}
				if (Kind == CXCursor_FunctionTemplate && ArgumentCount < 0)
				{
					clang_visitChildren(Cursor, [](CXCursor Child, CXCursor, CXClientData Data)
					{
						if (clang_getCursorKind(Child) != CXCursor_ParmDecl) { return CXChildVisit_Continue; }
						auto& Value = *static_cast<Symbol*>(Data);
						Symbol::Parameter Parameter;
						Parameter.Name = ClangString(clang_getCursorSpelling(Child));
						if (Parameter.Name.empty()) { Parameter.Name = "arg" + std::to_string(Value.Parameters.size()); }
						Parameter.TypeInfo = MakeType(clang_getCursorType(Child));
						Value.Parameters.push_back(std::move(Parameter));
						return CXChildVisit_Continue;
					}, &Result);
				}
				if (Kind == CXCursor_FunctionTemplate || clang_Cursor_isNull(clang_getSpecializedCursorTemplate(Cursor)) == 0)
				{
					Result.TemplateIdentity = Result.Usr;
					Result.TemplateInstantiated = Kind != CXCursor_FunctionTemplate;
				}
			}
			else { Result.Return = MakeType(clang_getCursorType(Cursor)); }
			Result.ParameterSignature = ParameterSignature(Result);
			Result.OverloadKey = Result.CanonicalName + "|" + Result.ParameterSignature;
			Context.Symbols->push_back(std::move(Result));
		}
	}
	return CXChildVisit_Recurse;
}

std::string PortableArgument(const std::string& Argument)
{
	for (const std::string& Prefix : {std::string("-I"), std::string("-isystem"), std::string("-iquote"), std::string("-idirafter"), std::string("-imsvc"), std::string("-include")})
	{
		if (Argument.rfind(Prefix, 0) == 0 && Argument.size() > Prefix.size())
		{
			std::string Suffix = Argument.substr(Prefix.size());
			std::string Delimiter;
			if (Prefix == "-include" && !Suffix.empty() && Suffix[0] == '=')
			{
				Delimiter = "=";
				Suffix.erase(0, 1);
			}
			if (Absolute(Suffix)) { return Prefix + Delimiter + "<path>"; }
		}
	}
	const size_t Equals = Argument.find('=');
	if (Equals != std::string::npos && Absolute(Argument.substr(Equals + 1)))
	{
		return Argument.substr(0, Equals + 1) + "<path>";
	}
	if (Absolute(Argument)) { return "<path>"; }
	return Argument;
}

bool IsIncludeOption(const std::string& Argument)
{
	return Argument == "-I" || Argument == "-isystem" || Argument == "-iquote" || Argument == "-idirafter"
		|| Argument == "-imsvc" || Argument == "-include" || Argument == "/FI" || Argument == "/imsvc";
}

bool IsJoinedIncludeOption(const std::string& Argument)
{
	for (const std::string& Prefix : {std::string("-I"), std::string("-isystem"), std::string("-iquote"), std::string("-idirafter"), std::string("-imsvc"), std::string("-include"), std::string("/FI"), std::string("/imsvc")})
	{
		if (Prefix == "-include" && Argument.rfind("-include-pch", 0) == 0) { continue; }
		if (Argument.rfind(Prefix, 0) == 0 && Argument.size() > Prefix.size()) { return true; }
	}
	return false;
}

std::string SemanticCategory(const std::string& Argument)
{
	if (Argument.rfind("-std=", 0) == 0 || Argument.rfind("-x", 0) == 0 || Argument.rfind("/std:", 0) == 0
		|| Argument == "--driver-mode=cl" || Argument.rfind("-f", 0) == 0 || Argument.rfind("/clang:", 0) == 0)
	{
		return "language";
	}
	if (Argument.rfind("-W", 0) == 0 || Argument.rfind("/W", 0) == 0 || Argument.rfind("/wd", 0) == 0
		|| Argument.rfind("/we", 0) == 0 || Argument.rfind("/wo", 0) == 0 || Argument.rfind("/w", 0) == 0)
	{
		return "warning-policy";
	}
	if (Argument == "-D" || Argument == "/D" || Argument.rfind("-D", 0) == 0 || Argument.rfind("/D", 0) == 0)
	{
		return "defines";
	}
	return "frontend";
}

void WriteType(std::ostream& Out, const Symbol::Type& Type)
{
	Out << "{\"canonicalName\":" << Json(Type.Name) << ",\"const\":" << (Type.Const ? "true" : "false")
		<< ",\"sourceSpelling\":" << Json(Type.SourceSpelling)
		<< ",\"enumUnderlyingBytes\":" << Type.EnumUnderlyingBytes
		<< ",\"reference\":" << (Type.Reference ? "true" : "false") << ",\"pointer\":" << (Type.Pointer ? "true" : "false")
		<< ",\"ownership\":" << Json(Type.Ownership) << "}";
}


// Use real expressions, rather than traits: container copy bodies can be ill
// formed even when their declared special members are publicly accessible.
void CollectCacheDependencies(CXTranslationUnit Unit, std::vector<std::string>& Files)
{
    clang_getInclusions(Unit, [](CXFile File, CXSourceLocation*, unsigned Depth, CXClientData Data)
    {
        if (Depth) static_cast<std::vector<std::string>*>(Data)->push_back(ClangString(clang_getFileName(File)));
    }, &Files);
}

bool ProvePlainRecords(std::vector<Symbol>& Symbols, CXIndex Index,
    const std::string& Output, const std::string& Includes,
    const std::vector<const char*>& Arguments, WalkContext& Context, std::vector<std::string>& CacheDependencies)
{
    std::vector<size_t> Records;
    std::vector<std::string> Fields, Combined;
    for (size_t I = 0; I < Symbols.size(); ++I) {
        const Symbol& R = Symbols[I];
        if (R.Kind != "type" || !R.Definition || R.Access != "public" || R.Generated || R.Deprecated
            || !R.ReflectionKind.empty() || R.TemplateDependent || R.TemplateInstantiated
            || (R.DeclarationKind != "StructDecl" && R.DeclarationKind != "ClassDecl")
            || R.CanonicalName.find('<') != std::string::npos) continue;
        Records.push_back(I);
        std::string FieldBody;
        for (const Symbol& M : Symbols)
            if (M.Owner == R.CanonicalName && M.Kind == "data-member" && M.Access == "public" && !M.BitField)
                FieldBody += "(void)&p->" + M.CanonicalName.substr(M.CanonicalName.rfind("::") + 2) + ";\n";
        Fields.push_back(FieldBody);
        Combined.push_back("namespace ABPlainProbe" + std::to_string(I) + " { using T = ::" + R.CanonicalName + ";\n"
            "static_assert(sizeof(T) > 0); void Dtor(T* p) { p->~T(); }\n"
            "void Default(void* p) { new(p) T(); }\n"
            "void Copy(void* p, const T& v) { new(p) T(v); }\n"
            "void Assign(T& p, const T& v) { p = v; }\n"
            "void Fields(T* p) {" + FieldBody + "}\n}\n");
    }
    // CXUnsavedFile requires a real file identity. Keep it outside the engine
    // installation, and keep the include prefix unchanged across reparses.
    const std::filesystem::path Filename = std::filesystem::temp_directory_path()
        / ("asab-" + std::filesystem::path(Output).filename().string() + ".cpp");
    const std::string FilenameText = Filename.string();
    const std::string PrefixIncludes = "#pragma clang diagnostic error \"-Wdelete-incomplete\"\n"
        + Includes + "\n#include <new>\n";
    { std::ofstream File(Filename, std::ios::binary); if (!File) return false; File << PrefixIncludes; }
    CXTranslationUnit CachedUnit = nullptr;
    std::string LastDiagnostic;
    bool ReferencesCollected = false;
    struct ReferenceCollection {
        WalkContext* Context;
        std::map<std::string, std::vector<Symbol*>> ByUsr;
    } ReferenceTargets{&Context, {}};
    for (auto& S : Symbols)
        if (!S.Usr.empty() && S.Kind != "type") ReferenceTargets.ByUsr[S.Usr].push_back(&S);
    auto Probe = [&](const std::string& Body, bool Cache) {
        const std::string Source = PrefixIncludes + Body;
        CXUnsavedFile Input{FilenameText.c_str(), Source.c_str(), static_cast<unsigned long>(Source.size())};
        CXTranslationUnit FreshUnit = nullptr;
        CXTranslationUnit& Unit = Cache ? CachedUnit : FreshUnit;
        bool Parsed;
        if (Unit == nullptr) {
            const unsigned Flags = Cache ? CXTranslationUnit_PrecompiledPreamble | CXTranslationUnit_CreatePreambleOnFirstParse : CXTranslationUnit_None;
            Parsed = clang_parseTranslationUnit2(Index, FilenameText.c_str(), Arguments.data(),
                static_cast<int>(Arguments.size()), &Input, 1, Flags, &Unit) == CXError_Success;
        } else {
            Parsed = clang_reparseTranslationUnit(Unit, 1, &Input, clang_defaultReparseOptions(Unit)) == 0;
            if (!Parsed) { clang_disposeTranslationUnit(Unit); Unit = nullptr; }
        }
        bool Passed = Parsed && Unit != nullptr;
        LastDiagnostic.clear();
        if (Unit != nullptr && !ReferencesCollected) {
            // The declaration TU deliberately skips bodies. Reuse this existing
            // full Sema parse to observe macro-expanded inline references without
            // adding a second full parse per record or reparsing every method.
            clang_visitChildren(clang_getTranslationUnitCursor(Unit),
                [](CXCursor Cursor, CXCursor, CXClientData Data) {
                    auto& Targets = *static_cast<ReferenceCollection*>(Data);
                    const auto Found = Targets.ByUsr.find(ClangString(clang_getCursorUSR(Cursor)));
                    if (Found != Targets.ByUsr.end()) {
                        VariableReferenceScan Scan{Targets.Context, {}};
                        clang_visitChildren(Cursor, VisitVariableReference, &Scan);
                        for (Symbol* S : Found->second) {
                            S->VariableReferences.clear();
                            for (const auto& Entry : Scan.References) S->VariableReferences.push_back(Entry.second);
                        }
                        return CXChildVisit_Continue;
                    }
                    const auto Kind = clang_getCursorKind(Cursor);
                    return Kind == CXCursor_Namespace || Kind == CXCursor_StructDecl || Kind == CXCursor_ClassDecl
                        || Kind == CXCursor_LinkageSpec ? CXChildVisit_Recurse : CXChildVisit_Continue;
                }, &ReferenceTargets);
            ReferencesCollected = true;
        }
        if (Unit != nullptr) {
            CollectCacheDependencies(Unit, CacheDependencies);
            for (unsigned I = 0; I < clang_getNumDiagnostics(Unit); ++I) {
                CXDiagnostic D = clang_getDiagnostic(Unit, I);
                if (clang_getDiagnosticSeverity(D) >= CXDiagnostic_Error) {
                    Passed = false;
                    if (LastDiagnostic.empty()) LastDiagnostic = ClangString(clang_getDiagnosticSpelling(D));
                }
                clang_disposeDiagnostic(D);
            }
        }
        if (!Passed && LastDiagnostic.empty()) LastDiagnostic = "libclang semantic parse failed";
        if (!Cache && Unit != nullptr) clang_disposeTranslationUnit(Unit);
        return Passed;
    };
    if (Records.empty()) {
        if (!ReferenceTargets.ByUsr.empty()) Probe("", false);
        return true;
    }
    std::vector<bool> AllPassed(Records.size(), false);
    // Even one rejected record needs up to six semantic checks. Reuse
    // its include preamble; the initial group still uses a fresh TU.
    const bool CacheFailures = true;
    // Only a diagnostic-free group grants capabilities. Split every failed
    // group, so one failed template specialization cannot hide another caller.
    auto Group = [&](auto&& Self, size_t Begin, size_t End, bool Cache) -> void {
        std::string Body;
        for (size_t I = Begin; I < End; ++I) Body += Combined[I];
        if (Probe(Body, Cache)) {
            for (size_t I = Begin; I < End; ++I) AllPassed[I] = true;
        } else if (End - Begin > 1) {
            const size_t Middle = Begin + (End - Begin) / 2;
            Self(Self, Begin, Middle, CacheFailures);
            Self(Self, Middle, End, CacheFailures);
        }
    };
    Group(Group, 0, Records.size(), false);
    std::vector<size_t> Constructors;
    std::vector<std::string> ConstructorBodies;
    for (size_t R = 0; R < Records.size(); ++R) {
        Symbol& Record = Symbols[Records[R]];
        const std::string T = Record.CanonicalName;
        const std::string Prefix = "using ABPlainT = " + T + ";\n";
        std::map<std::string, std::string> Diagnostics;
        auto Capability = [&](const std::string& Key, const std::string& Body) {
            const bool Passed = Probe(Body, CacheFailures);
            if (!Passed) Diagnostics.emplace(Key, LastDiagnostic);
            return Passed;
        };
        const bool Complete = AllPassed[R] || Capability("complete", Prefix + "static_assert(sizeof(ABPlainT) > 0);\n");
        const bool Destruct = AllPassed[R] || (Complete && Capability("destruct", Prefix + "void ABProbe(ABPlainT* p) { p->~ABPlainT(); }\n"));
        const bool Default = AllPassed[R] || (Destruct && Capability("default", Prefix + "void ABProbe(void* p) { new(p) ABPlainT(); }\n"));
        const bool Copy = AllPassed[R] || (Destruct && Capability("copy", Prefix + "void ABProbe(void* p, const ABPlainT& v) { new(p) ABPlainT(v); }\n"));
        const bool Assign = AllPassed[R] || (Destruct && Capability("assign", Prefix + "void ABProbe(ABPlainT& p, const ABPlainT& v) { p = v; }\n"));
        const bool Addressable = AllPassed[R] || (Destruct && Capability("fields", Prefix + "void ABProbe(ABPlainT* p) {" + Fields[R] + "}\n"));
        std::ostringstream Out;
        Out << "{\"version\":1,\"complete\":" << (Complete ? "true" : "false")
            << ",\"destruct\":" << (Destruct ? "true" : "false")
            << ",\"default\":" << (Default ? "true" : "false")
            << ",\"copy\":" << (Copy ? "true" : "false")
            << ",\"assign\":" << (Assign ? "true" : "false")
            << ",\"fields\":" << (Addressable ? "true" : "false") << ",\"diagnostics\":{";
        bool First = true;
        for (const auto& D : Diagnostics) {
            if (!First) Out << ',';
            First = false;
            Out << Json(D.first) << ':' << Json(D.second);
        }
        Out << "}}";
        Record.PlainProof = Out.str();
        for (Symbol& M : Symbols) {
            if (M.Owner != T || M.DeclarationKind != "Constructor" || M.Access != "public"
                || M.Deleted || M.TemplateDependent || M.Variadic || M.Parameters.empty()
                || (M.CopyConstructor && M.Parameters.size() == 1)) continue;
            std::string Parameters, Values;
            for (size_t I = 0; I < M.Parameters.size(); ++I) {
                if (I) { Parameters += ", "; Values += ", "; }
                const std::string Type = M.Parameters[I].TypeInfo.SourceSpelling;
                Parameters += Type + " arg" + std::to_string(I);
                Values += "static_cast<" + Type + ">(arg" + std::to_string(I) + ")";
            }
            if (!Destruct) continue;
            Constructors.push_back(static_cast<size_t>(&M - Symbols.data()));
            ConstructorBodies.push_back("namespace ABPlainCtor" + std::to_string(Constructors.back())
                + " { " + Prefix + "void ABProbe(void* p, " + Parameters
                + ") { new(p) ABPlainT(" + Values + "); } }\n");
        }
    }
    // Most public parameter constructors are valid. Check them together,
    // splitting failed groups so an ill-formed specialization cannot hide
    // another caller. Never grant a constructor from a diagnostic-bearing TU.
    auto ConstructorGroup = [&](auto&& Self, size_t Begin, size_t End) -> void {
        if (Begin == End) return;
        std::string Body;
        for (size_t I = Begin; I < End; ++I) Body += ConstructorBodies[I];
        if (Probe(Body, true)) {
            for (size_t I = Begin; I < End; ++I)
                Symbols[Constructors[I]].PlainConstructorProven = true;
        } else if (End - Begin > 1) {
            const size_t Middle = Begin + (End - Begin) / 2;
            Self(Self, Begin, Middle);
            Self(Self, Middle, End);
        }
    };
    ConstructorGroup(ConstructorGroup, 0, Constructors.size());
    if (CachedUnit != nullptr) clang_disposeTranslationUnit(CachedUnit);
    std::error_code Error;
    std::filesystem::remove(Filename, Error);
    return true;
}

void WriteSymbol(std::ostream& Out, const Symbol& SymbolValue)
{
	Out << "{\"targetModule\":" << Json(SymbolValue.TargetModule) << ",\"declaringModule\":" << Json(SymbolValue.DeclaringModule)
		<< ",\"canonicalName\":" << Json(SymbolValue.CanonicalName) << ",\"kind\":" << Json(SymbolValue.Kind)
		<< ",\"declarationKind\":" << Json(SymbolValue.DeclarationKind) << ",\"owner\":" << Json(SymbolValue.Owner)
		<< ",\"usr\":" << Json(SymbolValue.Usr) << ",\"definition\":" << (SymbolValue.Definition ? "true" : "false")
		<< ",\"plainCompilerProof\":" << (SymbolValue.PlainProof.empty() ? "null" : SymbolValue.PlainProof)
		<< ",\"plainConstructorProven\":" << (SymbolValue.PlainConstructorProven ? "true" : "false")
		<< ",\"constMethod\":" << (SymbolValue.ConstMethod ? "true" : "false")
		<< ",\"deprecated\":" << (SymbolValue.Deprecated ? "true" : "false")
		<< ",\"deleted\":" << (SymbolValue.Deleted ? "true" : "false")
        << ",\"defaultConstructor\":" << (SymbolValue.DefaultConstructor ? "true" : "false")
        << ",\"copyConstructor\":" << (SymbolValue.CopyConstructor ? "true" : "false")
        << ",\"copyAssignment\":" << (SymbolValue.CopyAssignment ? "true" : "false")
		<< ",\"bitField\":" << (SymbolValue.BitField ? "true" : "false")
		<< ",\"variadic\":" << (SymbolValue.Variadic ? "true" : "false")
		<< ",\"templateInstantiated\":" << (SymbolValue.TemplateInstantiated ? "true" : "false")
		<< ",\"generated\":" << (SymbolValue.Generated ? "true" : "false")
		<< ",\"mangledName\":" << Json(SymbolValue.MangledName)
		<< ",\"reflectionKind\":" << Json(SymbolValue.ReflectionKind)
		<< ",\"reflectionSpecifiers\":" << Json(SymbolValue.ReflectionSpecifiers)
		<< ",\"reflectionPathSource\":" << Json(SymbolValue.ReflectionPath.empty() ? "none" : "header-uht-macro")
		<< ",\"definitionIncludeHeader\":" << Json(SymbolValue.DefinitionIncludeHeader)
		<< ",\"headerPath\":" << Json(SymbolValue.HeaderPath) << ",\"line\":" << SymbolValue.Line << ",\"column\":" << SymbolValue.Column
		<< ",\"access\":" << Json(SymbolValue.Access) << ",\"exportMacro\":" << Json(SymbolValue.ExportMacro)
		<< ",\"exported\":" << (SymbolValue.Exported ? "true" : "false")
		<< ",\"dllLinkage\":" << (SymbolValue.DllLinkage ? "true" : "false")
		<< ",\"inline\":" << (SymbolValue.Inline ? "true" : "false") << ",\"static\":" << (SymbolValue.Static ? "true" : "false")
		<< ",\"virtual\":" << (SymbolValue.Virtual ? "true" : "false") << ",\"final\":" << (SymbolValue.Final ? "true" : "false")
		<< ",\"pureVirtual\":" << (SymbolValue.PureVirtual ? "true" : "false")
		<< ",\"pureVirtualKnown\":" << (SymbolValue.PureVirtualKnown ? "true" : "false")
		<< ",\"refQualifier\":" << SymbolValue.RefQualifier
		<< ",\"exceptionSpecification\":" << SymbolValue.ExceptionSpecification
		<< ",\"finalDetection\":" << Json(SymbolValue.FinalDetectionAvailable ? "cxx-final-attr" : "unavailable")
		<< ",\"templateDependent\":" << (SymbolValue.TemplateDependent ? "true" : "false") << ",\"parameterSignature\":" << Json(SymbolValue.ParameterSignature)
		<< ",\"templateIdentity\":" << Json(SymbolValue.TemplateIdentity)
		<< ",\"overloadKey\":" << Json(SymbolValue.OverloadKey)
		<< ",\"documentation\":" << Json(SymbolValue.Documentation) << ",\"reflectionPath\":" << Json(SymbolValue.ReflectionPath)
		<< ",\"returnType\":"; WriteType(Out, SymbolValue.Return); Out << ",\"parameters\":[";
		for (size_t Index = 0; Index < SymbolValue.Parameters.size(); ++Index)
		{
			if (Index != 0) Out << ',';
			Out << "{\"name\":" << Json(SymbolValue.Parameters[Index].Name) << ",\"type\":";
			WriteType(Out, SymbolValue.Parameters[Index].TypeInfo); Out << '}';
		}
    Out << "],\"variableReferences\":[";
    for (size_t Index = 0; Index < SymbolValue.VariableReferences.size(); ++Index) {
        if (Index != 0) Out << ',';
        const auto& Reference = SymbolValue.VariableReferences[Index];
        Out << "{\"canonicalName\":" << Json(Reference.CanonicalName)
            << ",\"mangledName\":" << Json(Reference.MangledName)
            << ",\"headerPath\":" << Json(Reference.HeaderPath) << '}';
    }
    Out << "]}";
}

std::string EdgeKey(const InheritanceEdge& Edge)
{
	auto Frame = [](const std::string& Value)
	{
		return std::to_string(Value.size()) + "#" + Value;
	};
	return Frame(Edge.TargetModule) + Frame(Edge.DeclaringModule) + Frame(Edge.DerivedOwnerModule)
		+ Frame(Edge.DerivedCanonicalName) + Frame(Edge.BaseCanonicalName);
}

bool EdgeCompatible(const InheritanceEdge& Left, const InheritanceEdge& Right)
{
	return Left.TargetModule == Right.TargetModule && Left.DeclaringModule == Right.DeclaringModule
		&& Left.DerivedOwnerModule == Right.DerivedOwnerModule
		&& (!Left.BaseOwnerKnown || !Right.BaseOwnerKnown || Left.BaseOwnerModule == Right.BaseOwnerModule)
		&& Left.DerivedCanonicalName == Right.DerivedCanonicalName
		&& Left.BaseCanonicalName == Right.BaseCanonicalName
		&& (Left.DerivedUsr.empty() || Right.DerivedUsr.empty() || Left.DerivedUsr == Right.DerivedUsr)
		&& (Left.BaseUsr.empty() || Right.BaseUsr.empty() || Left.BaseUsr == Right.BaseUsr)
		&& Left.HeaderPath == Right.HeaderPath && Left.Access == Right.Access
		&& Left.Virtual == Right.Virtual && Left.VirtualKnown == Right.VirtualKnown
		&& Left.TemplateDependent == Right.TemplateDependent && Left.TemplateDependentKnown == Right.TemplateDependentKnown
		&& (!Left.ResolvedKnown || !Right.ResolvedKnown || Left.Resolved == Right.Resolved);
}

void MergeEdge(InheritanceEdge& Existing, const InheritanceEdge& Candidate)
{
	if (Existing.DerivedUsr.empty()) { Existing.DerivedUsr = Candidate.DerivedUsr; }
	if (Existing.BaseUsr.empty()) { Existing.BaseUsr = Candidate.BaseUsr; }
	if (!Existing.BaseOwnerKnown && Candidate.BaseOwnerKnown)
	{
		Existing.BaseOwnerKnown = true;
		Existing.BaseOwnerModule = Candidate.BaseOwnerModule;
	}
	if (!Existing.ResolvedKnown && Candidate.ResolvedKnown)
	{
		Existing.ResolvedKnown = true;
		Existing.Resolved = Candidate.Resolved;
	}
	if (std::tie(Candidate.HeaderPath, Candidate.Line, Candidate.Column)
		< std::tie(Existing.HeaderPath, Existing.Line, Existing.Column))
	{
		Existing.HeaderPath = Candidate.HeaderPath;
		Existing.Line = Candidate.Line;
		Existing.Column = Candidate.Column;
	}
}

bool TypeFacetFactsValid(const TypeFacet& Facet)
{
	return Facet.Definition
		|| (!Facet.VirtualScanComplete && !Facet.VirtualScanCompleteKnown
			&& !Facet.DirectVirtualMethods && !Facet.DirectVirtualMethodsKnown
			&& !Facet.SlicingRisk && !Facet.SlicingRiskKnown);
}

bool TypeFacetCompatible(const TypeFacet& Left, const TypeFacet& Right)
{
	const bool DefinitionEnrichment = Left.DefinitionKnown && Right.DefinitionKnown
		&& Left.Definition != Right.Definition && (Left.Definition || Right.Definition);
	const bool LeftForward = Left.DefinitionKnown && !Left.Definition;
	const bool RightForward = Right.DefinitionKnown && !Right.Definition;
	return TypeFacetFactsValid(Left) && TypeFacetFactsValid(Right)
		&& Left.TargetModule == Right.TargetModule && Left.DeclaringModule == Right.DeclaringModule
		&& Left.OwnerModule == Right.OwnerModule && Left.CanonicalName == Right.CanonicalName
		&& (Left.Usr.empty() || Right.Usr.empty() || Left.Usr == Right.Usr)
		&& Left.HeaderPath == Right.HeaderPath
		&& (!Left.DefinitionKnown || !Right.DefinitionKnown || Left.Definition == Right.Definition || DefinitionEnrichment)
		&& (LeftForward || RightForward || !Left.VirtualScanCompleteKnown || !Right.VirtualScanCompleteKnown || Left.VirtualScanComplete == Right.VirtualScanComplete)
		&& (LeftForward || RightForward || !Left.DirectVirtualMethodsKnown || !Right.DirectVirtualMethodsKnown || Left.DirectVirtualMethods == Right.DirectVirtualMethods)
		&& (LeftForward || RightForward || !Left.SlicingRiskKnown || !Right.SlicingRiskKnown || Left.SlicingRisk == Right.SlicingRisk);
}

void MergeTypeFacet(TypeFacet& Existing, const TypeFacet& Candidate)
{
	if (Existing.Usr.empty()) { Existing.Usr = Candidate.Usr; }
	if (Candidate.Definition && Candidate.DefinitionKnown && Existing.DefinitionKnown && !Existing.Definition)
	{
		Existing.Definition = true;
		Existing.VirtualScanComplete = Candidate.VirtualScanComplete;
		Existing.VirtualScanCompleteKnown = Candidate.VirtualScanCompleteKnown;
		Existing.DirectVirtualMethods = Candidate.DirectVirtualMethods;
		Existing.DirectVirtualMethodsKnown = Candidate.DirectVirtualMethodsKnown;
		Existing.SlicingRisk = Candidate.SlicingRisk;
		Existing.SlicingRiskKnown = Candidate.SlicingRiskKnown;
	}
	if (!Existing.DefinitionKnown && Candidate.DefinitionKnown) { Existing.DefinitionKnown = true; Existing.Definition = Candidate.Definition; }
	if (!Existing.VirtualScanCompleteKnown && Candidate.VirtualScanCompleteKnown) { Existing.VirtualScanCompleteKnown = true; Existing.VirtualScanComplete = Candidate.VirtualScanComplete; }
	if (!Existing.DirectVirtualMethodsKnown && Candidate.DirectVirtualMethodsKnown) { Existing.DirectVirtualMethodsKnown = true; Existing.DirectVirtualMethods = Candidate.DirectVirtualMethods; }
	if (!Existing.SlicingRiskKnown && Candidate.SlicingRiskKnown) { Existing.SlicingRiskKnown = true; Existing.SlicingRisk = Candidate.SlicingRisk; }
}

void WriteInheritanceEdge(std::ostream& Out, const InheritanceEdge& Edge)
{
	Out << "{\"targetModule\":" << Json(Edge.TargetModule)
		<< ",\"declaringModule\":" << Json(Edge.DeclaringModule)
		<< ",\"derivedOwnerModule\":" << Json(Edge.DerivedOwnerModule)
		<< ",\"baseOwnerKnown\":" << (Edge.BaseOwnerKnown ? "true" : "false")
		<< ",\"baseOwnerModule\":" << Json(Edge.BaseOwnerModule)
		<< ",\"derivedCanonicalName\":" << Json(Edge.DerivedCanonicalName)
		<< ",\"baseCanonicalName\":" << Json(Edge.BaseCanonicalName)
		<< ",\"derivedUsr\":" << Json(Edge.DerivedUsr)
		<< ",\"baseUsr\":" << Json(Edge.BaseUsr)
		<< ",\"headerPath\":" << Json(Edge.HeaderPath)
		<< ",\"line\":" << Edge.Line << ",\"column\":" << Edge.Column
		<< ",\"access\":" << Json(Edge.Access)
		<< ",\"virtual\":" << (Edge.Virtual ? "true" : "false")
		<< ",\"virtualKnown\":" << (Edge.VirtualKnown ? "true" : "false")
		<< ",\"templateDependent\":" << (Edge.TemplateDependent ? "true" : "false")
		<< ",\"templateDependentKnown\":" << (Edge.TemplateDependentKnown ? "true" : "false")
		<< ",\"resolved\":" << (Edge.Resolved ? "true" : "false")
		<< ",\"resolvedKnown\":" << (Edge.ResolvedKnown ? "true" : "false") << "}";
}

void WriteTypeFacet(std::ostream& Out, const TypeFacet& Facet)
{
	Out << "{\"targetModule\":" << Json(Facet.TargetModule)
		<< ",\"declaringModule\":" << Json(Facet.DeclaringModule)
		<< ",\"ownerModule\":" << Json(Facet.OwnerModule)
		<< ",\"canonicalName\":" << Json(Facet.CanonicalName)
		<< ",\"usr\":" << Json(Facet.Usr)
		<< ",\"headerPath\":" << Json(Facet.HeaderPath)
		<< ",\"definition\":" << (Facet.Definition ? "true" : "false")
		<< ",\"definitionKnown\":" << (Facet.DefinitionKnown ? "true" : "false")
		<< ",\"virtualScanComplete\":" << (Facet.VirtualScanComplete ? "true" : "false")
		<< ",\"virtualScanCompleteKnown\":" << (Facet.VirtualScanCompleteKnown ? "true" : "false")
		<< ",\"directVirtualMethods\":" << (Facet.DirectVirtualMethods ? "true" : "false")
		<< ",\"directVirtualMethodsKnown\":" << (Facet.DirectVirtualMethodsKnown ? "true" : "false")
		<< ",\"slicingRisk\":" << (Facet.SlicingRisk ? "true" : "false")
		<< ",\"slicingRiskKnown\":" << (Facet.SlicingRiskKnown ? "true" : "false") << "}";
}
}

int main(int argc, char** argv)
{
	Options OptionsValue;
	if (!ParseOptions(argc, argv, OptionsValue)) { std::cerr << "invalid or incomplete options\n"; return 2; }
	if (!LoadCompileArgsFile(OptionsValue)) { std::cerr << "compile argument file is invalid\n"; return 9; }
	if (!ValidatePchArguments(OptionsValue.CompileArgs)) { std::cerr << "-include-pch spelling is invalid or ambiguous\n"; return 9; }
	const std::string ClangVersion = ClangString(clang_getClangVersion());
	const std::string ExpectedClangVersion = OptionsValue.ToolVersion.rfind("clang-", 0) == 0 ? OptionsValue.ToolVersion.substr(6) : OptionsValue.ToolVersion;
	if (ClangVersion.find(ExpectedClangVersion) == std::string::npos) { std::cerr << "libclang version does not match contract toolVersion\n"; return 8; }
	const std::filesystem::path Root = std::filesystem::absolute(OptionsValue.HeaderRoot);
	const std::filesystem::path Header = std::filesystem::absolute(OptionsValue.Header);
	PortablePathCache Paths(Root, OptionsValue.ProjectRoot);
	const std::string PortableHeader = Paths.ForPath(Header);
	if (PortableHeader.empty()) { std::cerr << "header is outside header-root\n"; return 3; }

	std::vector<const char*> Arguments;
	std::vector<std::string> ArgumentStorage;
	for (const std::string& Argument : OptionsValue.CompileArgs) { ArgumentStorage.push_back(Argument); }
	for (const std::string& Argument : ArgumentStorage) { Arguments.push_back(Argument.c_str()); }
	if (OptionsValue.Header.find('"') != std::string::npos) { std::cerr << "header path contains a quote\n"; return 10; }
	if (!OptionsValue.PublicProbeInclude.empty())
	{
		// This parse has only the public consumer's search paths, UBT definitions
		// and the public root spelled as in a generated binding TU.
		if (OptionsValue.PublicProbeInclude.find_first_of("\"\r\n") != std::string::npos) return 2;
		const std::string Filename = (std::filesystem::path(OptionsValue.Output).parent_path()
			/ "__AngelscriptAutoBindPublicProbe.cpp").generic_string();
		const std::string Contents = "#include <CoreMinimal.h>\n#include <" + OptionsValue.PublicProbeInclude + ">\n";
		CXUnsavedFile Input{Filename.c_str(), Contents.c_str(), static_cast<unsigned long>(Contents.size())};
		CXIndex Index = clang_createIndex(0, 0);
		CXTranslationUnit TU = nullptr;
		const auto Error = clang_parseTranslationUnit2(Index, Filename.c_str(), Arguments.data(), static_cast<int>(Arguments.size()),
			&Input, 1, CXTranslationUnit_SkipFunctionBodies, &TU);
		bool Valid = Error == CXError_Success && TU != nullptr;
		if (TU != nullptr)
		{
			for (unsigned I = 0; I < clang_getNumDiagnostics(TU); ++I)
			{
				const CXDiagnostic Diagnostic = clang_getDiagnostic(TU, I);
				Valid = Valid && clang_getDiagnosticSeverity(Diagnostic) < CXDiagnostic_Error;
				clang_disposeDiagnostic(Diagnostic);
			}
		}
		if (!Valid)
		{
			if (TU != nullptr) clang_disposeTranslationUnit(TU);
			clang_disposeIndex(Index);
			return 4;
		}
		struct Probe
		{
			PortablePathCache& Paths;
			const std::string& Header;
			CXFile InputFile;
			bool Direct = false;
			bool ValidPrefix = true;
			std::map<std::string, std::vector<std::string>> Chains;
		} Proof{Paths, PortableHeader, clang_getFile(TU, Filename.c_str()), false, true, {}};
		clang_getInclusions(TU, [](CXFile File, CXSourceLocation* Stack, unsigned Depth, CXClientData Data)
		{
			auto& Proof = *static_cast<Probe*>(Data);
			if (Depth == 0) return;
			// Stack is innermost first. Only the second synthetic include can
			// witness this root; neither CoreMinimal nor a force-include can.
			CXFile Root = nullptr;
			unsigned RootLine = 0;
			clang_getExpansionLocation(Stack[Depth - 1], &Root, &RootLine, nullptr, nullptr);
			if (Root == nullptr || Proof.InputFile == nullptr || !clang_File_isEqual(Root, Proof.InputFile)) return;
			const std::string Path = Proof.Paths.ForFile(File);
			if (Depth == 1 && RootLine == 1 && Path != "Engine/Source/Runtime/Core/Public/CoreMinimal.h")
				Proof.ValidPrefix = false;
			if (RootLine != 2) return;
			if (Depth == 1 && Path == Proof.Header) { Proof.Direct = true; return; }
			if (Depth < 2 || (Path.find("/Internal/") == std::string::npos && Path.find("/Private/") == std::string::npos)) return;
			std::vector<std::string> Chain;
			for (unsigned I = Depth - 1; I > 0; --I)
			{
				CXFile Parent = nullptr;
				clang_getExpansionLocation(Stack[I - 1], &Parent, nullptr, nullptr, nullptr);
				const std::string IncludedBy = Proof.Paths.ForFile(Parent);
				if (IncludedBy.empty()) return;
				Chain.push_back(IncludedBy);
			}
			if (Chain.front() != Proof.Header) return;
			Chain.push_back(Path);
			auto Existing = Proof.Chains.find(Path);
			if (Existing == Proof.Chains.end() || Chain < Existing->second) Proof.Chains[Path] = std::move(Chain);
		}, &Proof);
		std::vector<std::string> Dependencies;
		CollectCacheDependencies(TU, Dependencies);
		clang_disposeTranslationUnit(TU);
		clang_disposeIndex(Index);
		if (!Proof.Direct || !Proof.ValidPrefix) return 4;
		std::ofstream Output(OptionsValue.Output, std::ios::binary);
		Output << "{\"chains\":[";
		bool First = true;
		for (const auto& Entry : Proof.Chains)
		{
			if (!First) Output << ',';
			First = false;
			Output << '[';
			for (size_t I = 0; I < Entry.second.size(); ++I)
			{
				if (I) Output << ',';
				Output << Json(Entry.second[I]);
			}
			Output << ']';
		}
		Output << "],\"cacheDependencies\":[";
		for (size_t I = 0; I < Dependencies.size(); ++I) { if (I) Output << ','; Output << Json(Dependencies[I]); }
		Output << "]}\n";
		return Output.good() ? 0 : 6;
	}
	const std::string SyntheticFilename = (Header.parent_path() / "__AngelscriptAutoBindHeaderCollector.cpp").generic_string();
	// UE's deprecated forwarding headers use UE_DEPRECATED_HEADER before any
	// include. Their normal consumer has already included CoreMinimal.h.
	const bool UnrealHeader = PortableHeader.rfind("Engine/", 0) == 0;
	std::string SyntheticContents = UnrealHeader ? "#include \"CoreMinimal.h\"\n" : "";
	// AnimMTStats is an X-macro fragment, owned and expanded twice by AnimStats.
	// Parse its real owner, retaining only declarations located in the fragment.
	if (PortableHeader == "Engine/Source/Runtime/Engine/Public/Animation/AnimMTStats.h")
		SyntheticContents += "#include \"Animation/AnimStats.h\"\n";
	else
		SyntheticContents += "#include \"" + Header.generic_string() + "\"\n";
	CXUnsavedFile Unsaved;
	Unsaved.Filename = SyntheticFilename.c_str();
	Unsaved.Contents = SyntheticContents.c_str();
	Unsaved.Length = static_cast<unsigned long>(SyntheticContents.size());
	CXIndex Index = clang_createIndex(0, 0);
	CXTranslationUnit TranslationUnit = nullptr;
	const CXErrorCode ParseError = clang_parseTranslationUnit2(Index, SyntheticFilename.c_str(), Arguments.data(), static_cast<int>(Arguments.size()), &Unsaved, 1,
		CXTranslationUnit_DetailedPreprocessingRecord | CXTranslationUnit_SkipFunctionBodies, &TranslationUnit);
	// Clang diagnoses an experimental attribute before a class key, and supplies
	// the source ranges to move it after that key. Apply that move only in the
	// unsaved parse input, retaining the attribute and the original engine files.
	std::string RepairedFilename, RepairedContents;
	std::string RepairedHeader;
	unsigned RepairedLine = 0, RepairedColumn = 0, RepairedWidth = 0;
	if (ParseError == CXError_Success && TranslationUnit != nullptr && UnrealHeader)
	{
		for (unsigned I = 0; I < clang_getNumDiagnostics(TranslationUnit); ++I)
		{
			const CXDiagnostic Diagnostic = clang_getDiagnostic(TranslationUnit, I);
			const bool Misplaced = ClangString(clang_getDiagnosticSpelling(Diagnostic)) == "misplaced attributes; expected attributes here"
				&& clang_getDiagnosticNumFixIts(Diagnostic) == 2;
			CXFile Files[2] = {nullptr, nullptr};
			unsigned Begins[2] = {0, 0}, Ends[2] = {0, 0};
			if (Misplaced)
			{
				for (unsigned J = 0; J < 2; ++J)
				{
					CXSourceRange Range;
					clang_disposeString(clang_getDiagnosticFixIt(Diagnostic, J, &Range));
					CXFile EndFile = nullptr;
					clang_getFileLocation(clang_getRangeStart(Range), &Files[J], nullptr, nullptr, &Begins[J]);
					clang_getFileLocation(clang_getRangeEnd(Range), &EndFile, nullptr, nullptr, &Ends[J]);
					if (Files[J] == nullptr || EndFile == nullptr || !clang_File_isEqual(Files[J], EndFile)) Files[J] = nullptr;
				}
			}
			clang_disposeDiagnostic(Diagnostic);
			const int Remove = Begins[0] < Ends[0] && Begins[1] == Ends[1] ? 0
				: Begins[1] < Ends[1] && Begins[0] == Ends[0] ? 1 : -1;
			if (!Misplaced || Remove < 0 || Files[Remove] == nullptr || Files[1 - Remove] == nullptr
				|| !clang_File_isEqual(Files[Remove], Files[1 - Remove])) continue;
			const unsigned Begin = Begins[Remove], End = Ends[Remove], Insert = Begins[1 - Remove];
			size_t Length = 0;
			const char* Bytes = clang_getFileContents(TranslationUnit, Files[Remove], &Length);
			if (Bytes == nullptr || End > Insert || Insert > Length || Paths.ForFile(Files[Remove]).rfind("Engine/", 0) != 0) continue;
			const std::string Attribute(Bytes + Begin, Bytes + End);
			const std::string Between(Bytes + End, Bytes + Insert);
			std::string Key;
			for (const char C : Between) if (!std::isspace(static_cast<unsigned char>(C))) Key += C;
			if (Attribute.rfind("UE_EXPERIMENTAL(", 0) != 0 || Attribute.back() != ')'
				|| Attribute.find_first_of("\r\n") != std::string::npos || (Key != "class" && Key != "struct")) continue;
			RepairedFilename = ClangString(clang_getFileName(Files[Remove]));
			RepairedHeader = Paths.ForFile(Files[Remove]);
			RepairedLine = 1 + static_cast<unsigned>(std::count(Bytes, Bytes + Insert, '\n'));
			const char* LineStart = std::find(std::make_reverse_iterator(Bytes + Insert), std::make_reverse_iterator(Bytes), '\n').base();
			RepairedColumn = 1 + static_cast<unsigned>((Bytes + Insert) - LineStart);
			RepairedWidth = static_cast<unsigned>(Attribute.size() + 1);
			RepairedContents.assign(Bytes, Length);
			RepairedContents.insert(Insert, " " + Attribute);
			RepairedContents.replace(Begin, End - Begin, End - Begin, ' ');
			CXUnsavedFile Inputs[2] = {Unsaved, {RepairedFilename.c_str(), RepairedContents.c_str(), static_cast<unsigned long>(RepairedContents.size())}};
			if (clang_reparseTranslationUnit(TranslationUnit, 2, Inputs, clang_defaultReparseOptions(TranslationUnit)) != 0)
			{
				clang_disposeTranslationUnit(TranslationUnit);
				TranslationUnit = nullptr;
			}
			break;
		}
	}
	if (ParseError != CXError_Success)
	{
		std::cerr << "libclang parse error code: " << static_cast<int>(ParseError) << '\n';
	}
	std::vector<std::string> FailureDiagnostics;
	bool HasFatalDiagnostic = ParseError != CXError_Success || TranslationUnit == nullptr;
	if (TranslationUnit != nullptr)
	{
		for (unsigned DiagnosticIndex = 0; DiagnosticIndex < clang_getNumDiagnostics(TranslationUnit); ++DiagnosticIndex)
		{
			const CXDiagnostic Diagnostic = clang_getDiagnostic(TranslationUnit, DiagnosticIndex);
			const CXDiagnosticSeverity Severity = clang_getDiagnosticSeverity(Diagnostic);
			HasFatalDiagnostic = HasFatalDiagnostic || Severity == CXDiagnostic_Error || Severity == CXDiagnostic_Fatal;
			if (Severity == CXDiagnostic_Error || Severity == CXDiagnostic_Fatal)
			{
				const std::string Spelling = ClangString(clang_getDiagnosticSpelling(Diagnostic));
				std::cerr << "libclang diagnostic: " << Spelling << '\n';
				const size_t Opening = Spelling.find('\'');
				const size_t Closing = Opening == std::string::npos ? std::string::npos : Spelling.find('\'', Opening + 1);
				const bool Missing = Closing != std::string::npos && Spelling.substr(Closing + 1) == " file not found";
				CXFile File = nullptr;
				unsigned Line = 0, Column = 0;
				clang_getSpellingLocation(clang_getDiagnosticLocation(Diagnostic), &File, &Line, &Column, nullptr);
				const std::string Includer = Paths.ForFile(File);
				struct DiagnosticChain
				{
					PortablePathCache& Paths;
					std::string RequestedHeader, Includer;
					std::vector<std::string> Headers;
				} DiagnosticIncludes{Paths, PortableHeader, Includer, {}};
				clang_getInclusions(TranslationUnit, [](CXFile Included, CXSourceLocation* Stack, unsigned Depth, CXClientData Data)
				{
					auto& Context = *static_cast<DiagnosticChain*>(Data);
					const std::string Path = Context.Paths.ForFile(Included);
					if (Path != Context.Includer || !Context.Headers.empty()) return;
					for (unsigned Index = Depth; Index > 0; --Index)
					{
						CXFile Parent = nullptr;
						clang_getExpansionLocation(Stack[Index - 1], &Parent, nullptr, nullptr, nullptr);
						const std::string ParentPath = Context.Paths.ForFile(Parent);
						if (ParentPath == Context.RequestedHeader || !Context.Headers.empty()) Context.Headers.push_back(ParentPath);
					}
					if (Path == Context.RequestedHeader || !Context.Headers.empty()) Context.Headers.push_back(Path);
				}, &DiagnosticIncludes);
				std::ostringstream Failure;
				Failure << "{\"kind\":" << Json(Missing ? "missing-include" : "error")
					<< ",\"message\":" << Json(Spelling)
					<< ",\"include\":" << Json(Missing ? Spelling.substr(Opening + 1, Closing - Opening - 1) : "")
					<< ",\"includer\":" << Json(Includer) << ",\"line\":" << Line << ",\"column\":" << Column << ",\"includeChain\":[";
				for (size_t Index = 0; Index < DiagnosticIncludes.Headers.size(); ++Index)
				{
					if (Index) Failure << ',';
					Failure << Json(DiagnosticIncludes.Headers[Index]);
				}
				Failure << "]}";
				FailureDiagnostics.push_back(Failure.str());
			}
			clang_disposeDiagnostic(Diagnostic);
		}
	}
	if (HasFatalDiagnostic)
	{
		if (!OptionsValue.FailureOutput.empty())
		{
			std::ofstream Failure(OptionsValue.FailureOutput, std::ios::binary);
			Failure << "{\"schemaVersion\":1,\"kind\":\"translation-unit-failed\",\"helperStatus\":4,\"parseError\":" << static_cast<int>(ParseError) << ",\"diagnostics\":[";
			for (size_t DiagnosticIndex = 0; DiagnosticIndex < FailureDiagnostics.size(); ++DiagnosticIndex)
			{
				if (DiagnosticIndex) Failure << ',';
				Failure << FailureDiagnostics[DiagnosticIndex];
			}
			Failure << "]}\n";
		}
		if (TranslationUnit != nullptr) clang_disposeTranslationUnit(TranslationUnit);
		clang_disposeIndex(Index);
		std::cerr << "libclang translation unit failed\n";
		return 4;
	}
	std::vector<Symbol> Symbols;
	std::vector<InheritanceEdge> InheritanceEdges;
	std::vector<TypeFacet> TypeFacets;
	WalkContext Context{&OptionsValue, &Symbols, &InheritanceEdges, &TypeFacets, false, Paths, PortableHeader};
	Context.ModuleApiMacroToken = OptionsValue.DeclaringModule;
	std::transform(Context.ModuleApiMacroToken.begin(), Context.ModuleApiMacroToken.end(),
		Context.ModuleApiMacroToken.begin(), [](unsigned char Character) { return static_cast<char>(std::toupper(Character)); });
	Context.ModuleApiMacroToken += "_API";
	Context.RequestedFile = clang_getFile(TranslationUnit, Header.generic_string().c_str());
	std::ifstream HeaderStream(Header, std::ios::binary);
	Context.HeaderContents.assign(std::istreambuf_iterator<char>(HeaderStream), std::istreambuf_iterator<char>());
	if (RepairedHeader == PortableHeader) Context.HeaderContents = RepairedContents;
	clang_visitChildren(clang_getTranslationUnitCursor(TranslationUnit), VisitReflectionMacros, &Context);
	InclusionContext Inclusions{Root, Paths, {}, PortableHeader, {}, {}};
	clang_getInclusions(TranslationUnit, VisitInclusion, &Inclusions);
	// Private cache receipt includes SDK/resource headers outside portable roots.
	std::vector<std::string> CacheDependencies;
	CollectCacheDependencies(TranslationUnit, CacheDependencies);
	Context.ContinuationHeaders = Inclusions.Continuations;
	Context.ContinuationFiles = Inclusions.ContinuationFiles;
	clang_visitChildren(clang_getTranslationUnitCursor(TranslationUnit), Visit, &Context);
	for (Symbol& S : Symbols)
		if (S.HeaderPath == RepairedHeader && S.Line == RepairedLine && S.Column > RepairedColumn + RepairedWidth)
			S.Column -= RepairedWidth;
	for (InheritanceEdge& E : InheritanceEdges)
		if (E.HeaderPath == RepairedHeader && E.Line == RepairedLine && E.Column > RepairedColumn + RepairedWidth)
			E.Column -= RepairedWidth;
	std::sort(Inclusions.Headers.begin(), Inclusions.Headers.end());
	Inclusions.Headers.erase(std::unique(Inclusions.Headers.begin(), Inclusions.Headers.end()), Inclusions.Headers.end());
	// Dependency supplementation consumes reflected definitions, never plain bindings.
	const bool PlainProved = OptionsValue.ReflectedTypesOnly
		|| ProvePlainRecords(Symbols, Index, OptionsValue.Output, SyntheticContents, Arguments, Context, CacheDependencies);
	clang_disposeTranslationUnit(TranslationUnit);
	clang_disposeIndex(Index);
	if (!PlainProved) { std::cerr << "cannot create plain probe input\n"; return 5; }
	if (Context.InvalidInheritanceEdge)
	{
		return 7;
	}
	for (const TypeFacet& Candidate : TypeFacets)
	{
		if (!TypeFacetFactsValid(Candidate))
		{
			std::cerr << "type facet non-definition cannot carry scan facts\n";
			return 7;
		}
	}
	std::map<std::pair<std::string, std::string>, std::string> UsrSignatures;
	std::map<std::tuple<std::string, std::string, std::string, std::string, unsigned, unsigned>, std::string> ProjectionSignatures;
	for (const Symbol& Candidate : Symbols)
	{
		if (!Candidate.Usr.empty())
		{
			// libclang 19 can give conversion operators to two specializations
			// the same USR. Preserve that raw fact and disambiguate by mangling.
			auto ExistingUsr = UsrSignatures.emplace(std::make_pair(Candidate.Usr, Candidate.MangledName), Candidate.ParameterSignature);
			if (!ExistingUsr.second && ExistingUsr.first->second != Candidate.ParameterSignature)
			{
				std::cerr << "USR parameter/return signature mismatch: " << Candidate.Usr << '\n';
				return 7;
			}
		}
		// Macro-generated overloads may legitimately share one expansion location.
		// A non-empty USR is the stronger declaration identity; the source projection
		// is only a fail-closed fallback when libclang cannot provide one.
		if (Candidate.Usr.empty())
		{
			const auto Projection = std::make_tuple(Candidate.TargetModule, Candidate.DeclaringModule,
				Candidate.CanonicalName, Candidate.HeaderPath, Candidate.Line, Candidate.Column);
			auto ExistingProjection = ProjectionSignatures.emplace(Projection, Candidate.ParameterSignature);
			if (!ExistingProjection.second && ExistingProjection.first->second != Candidate.ParameterSignature)
			{
				std::cerr << "same declaration projection has a parameter/return signature mismatch: " << Candidate.CanonicalName << '\n';
				return 7;
			}
		}
	}
	std::sort(Symbols.begin(), Symbols.end(), [](const Symbol& Left, const Symbol& Right)
	{
		return std::tie(Left.CanonicalName, Left.OverloadKey, Left.HeaderPath, Left.Line, Left.Column)
			< std::tie(Right.CanonicalName, Right.OverloadKey, Right.HeaderPath, Right.Line, Right.Column);
	});
	std::vector<Symbol> UniqueSymbols;
	for (Symbol& Candidate : Symbols)
	{
		if (!UniqueSymbols.empty() && std::tie(UniqueSymbols.back().TargetModule, UniqueSymbols.back().DeclaringModule, UniqueSymbols.back().CanonicalName, UniqueSymbols.back().OverloadKey)
			== std::tie(Candidate.TargetModule, Candidate.DeclaringModule, Candidate.CanonicalName, Candidate.OverloadKey))
		{
			Symbol& Existing = UniqueSymbols.back();
			const bool SameCursorProjection = Existing.HeaderPath == Candidate.HeaderPath
				&& Existing.Line == Candidate.Line && Existing.Column == Candidate.Column;
			const bool SameDeclaration = !Existing.Usr.empty() && Existing.Usr == Candidate.Usr;
			if (!SameCursorProjection && !SameDeclaration)
			{
				std::cerr << "duplicate canonical overload: " << Candidate.CanonicalName
					<< " | " << Candidate.OverloadKey << '\n';
				return 7;
			}
			if (SameDeclaration && Existing.ParameterSignature != Candidate.ParameterSignature)
			{
				std::cerr << "redeclared parameter signature mismatch: " << Candidate.CanonicalName << '\n';
				return 7;
			}
			if (Candidate.Definition && !Existing.Definition)
			{
				const bool WasTemplateDependent = Existing.TemplateDependent;
				const bool WasExported = Existing.Exported;
				const bool WasDllLinkage = Existing.DllLinkage;
				const std::string WasExportMacro = Existing.ExportMacro;
				const bool WasInline = Existing.Inline;
				const bool WasStatic = Existing.Static;
				const bool WasVirtual = Existing.Virtual;
				const bool WasFinal = Existing.Final;
				const bool WasFinalDetectionAvailable = Existing.FinalDetectionAvailable;
				const std::string ExistingDocumentation = Existing.Documentation;
				Existing = Candidate;
				Existing.TemplateDependent |= WasTemplateDependent;
				Existing.Exported |= WasExported;
				Existing.DllLinkage |= WasDllLinkage;
				if (Existing.ExportMacro.empty()) { Existing.ExportMacro = WasExportMacro; }
				Existing.Inline |= WasInline;
				Existing.Static |= WasStatic;
				Existing.Virtual |= WasVirtual;
				Existing.Final |= WasFinal;
				Existing.FinalDetectionAvailable |= WasFinalDetectionAvailable;
				if (Existing.Documentation.empty()) { Existing.Documentation = ExistingDocumentation; }
			}
			else
			{
				Existing.Exported |= Candidate.Exported;
				Existing.DllLinkage |= Candidate.DllLinkage;
				if (Existing.ExportMacro.empty()) { Existing.ExportMacro = Candidate.ExportMacro; }
				Existing.Inline |= Candidate.Inline;
				Existing.Static |= Candidate.Static;
				Existing.Virtual |= Candidate.Virtual;
				Existing.Final |= Candidate.Final;
				Existing.FinalDetectionAvailable |= Candidate.FinalDetectionAvailable;
				Existing.TemplateDependent |= Candidate.TemplateDependent;
				if (Existing.Documentation.empty()) { Existing.Documentation = Candidate.Documentation; }
				if (Existing.Parameters.empty() && !Candidate.Parameters.empty()) { Existing.Parameters = Candidate.Parameters; Existing.Return = Candidate.Return; }
			}
			continue;
		}
		UniqueSymbols.push_back(std::move(Candidate));
	}
	Symbols = std::move(UniqueSymbols);
	std::sort(InheritanceEdges.begin(), InheritanceEdges.end(), [](const InheritanceEdge& Left, const InheritanceEdge& Right)
	{
		const std::string LeftKey = EdgeKey(Left);
		const std::string RightKey = EdgeKey(Right);
		return std::tie(LeftKey, Left.HeaderPath, Left.Line, Left.Column)
			< std::tie(RightKey, Right.HeaderPath, Right.Line, Right.Column);
	});
	std::vector<InheritanceEdge> UniqueInheritanceEdges;
	for (InheritanceEdge& Candidate : InheritanceEdges)
	{
		if (!UniqueInheritanceEdges.empty() && EdgeKey(UniqueInheritanceEdges.back()) == EdgeKey(Candidate))
		{
			InheritanceEdge& Existing = UniqueInheritanceEdges.back();
			if (!EdgeCompatible(Existing, Candidate))
			{
				std::cerr << "conflicting duplicate inheritance edge: " << EdgeKey(Candidate) << '\n';
				return 7;
			}
			MergeEdge(Existing, Candidate);
			continue;
		}
		UniqueInheritanceEdges.push_back(std::move(Candidate));
	}
	InheritanceEdges = std::move(UniqueInheritanceEdges);
	std::sort(TypeFacets.begin(), TypeFacets.end(), [](const TypeFacet& Left, const TypeFacet& Right)
	{
		return std::tie(Left.TargetModule, Left.DeclaringModule, Left.OwnerModule, Left.CanonicalName, Left.HeaderPath)
			< std::tie(Right.TargetModule, Right.DeclaringModule, Right.OwnerModule, Right.CanonicalName, Right.HeaderPath);
	});
	std::vector<TypeFacet> UniqueTypeFacets;
	for (TypeFacet& Candidate : TypeFacets)
	{
		if (!UniqueTypeFacets.empty())
		{
			TypeFacet& Existing = UniqueTypeFacets.back();
			const bool SameIdentity = Existing.TargetModule == Candidate.TargetModule
				&& Existing.DeclaringModule == Candidate.DeclaringModule && Existing.OwnerModule == Candidate.OwnerModule
				&& Existing.CanonicalName == Candidate.CanonicalName;
			if (SameIdentity)
			{
				if (!TypeFacetCompatible(Existing, Candidate))
				{
					std::cerr << "conflicting duplicate type facet: " << Candidate.CanonicalName << '\n';
					return 7;
				}
				MergeTypeFacet(Existing, Candidate);
				continue;
			}
		}
		UniqueTypeFacets.push_back(std::move(Candidate));
	}
	TypeFacets = std::move(UniqueTypeFacets);
	int IncludePathCount = 0;
	int DefineCount = 0;
	std::vector<std::string> SafeIncludePaths;
	std::vector<std::string> SafeDefines;
	for (size_t ArgumentIndex = 0; ArgumentIndex < OptionsValue.CompileArgs.size(); ++ArgumentIndex)
	{
		const std::string& Argument = OptionsValue.CompileArgs[ArgumentIndex];
		if (Argument == "-I" || Argument == "/I" || Argument == "-isystem"
			|| Argument == "-iquote" || Argument == "-idirafter" || Argument == "-imsvc" || Argument == "-include" || Argument == "/imsvc" || Argument == "/FI")
		{
			++IncludePathCount;
			if (ArgumentIndex + 1 < OptionsValue.CompileArgs.size()) { SafeIncludePaths.push_back(Absolute(OptionsValue.CompileArgs[++ArgumentIndex]) ? "<path>" : OptionsValue.CompileArgs[ArgumentIndex]); }
		}
		else if (Argument.rfind("-I", 0) == 0 || Argument.rfind("/I", 0) == 0 || Argument.rfind("/FI", 0) == 0 || Argument.rfind("-include", 0) == 0
			|| Argument.rfind("-isystem", 0) == 0 || Argument.rfind("-iquote", 0) == 0
			|| Argument.rfind("-idirafter", 0) == 0 || Argument.rfind("-imsvc", 0) == 0
			|| Argument.rfind("/imsvc", 0) == 0)
		{
			if (Argument.rfind("-include-pch", 0) == 0) { continue; }
			++IncludePathCount;
			const size_t PrefixLength = Argument.rfind("/FI", 0) == 0 ? 3
				: Argument.rfind("-include", 0) == 0 ? 8
				: Argument.rfind("-isystem", 0) == 0 ? 8
				: Argument.rfind("-iquote", 0) == 0 ? 7
				: Argument.rfind("-idirafter", 0) == 0 ? 10
				: (Argument.rfind("-imsvc", 0) == 0 || Argument.rfind("/imsvc", 0) == 0) ? 6 : 2;
			std::string Path = Argument.substr(PrefixLength);
			if (Argument.rfind("-include=", 0) == 0 && !Path.empty() && Path[0] == '=') { Path.erase(0, 1); }
			SafeIncludePaths.push_back(Absolute(Path) ? "<path>" : Path);
		}
		else if ((Argument == "-D" || Argument == "/D") && ArgumentIndex + 1 < OptionsValue.CompileArgs.size())
		{
			++DefineCount;
			SafeDefines.push_back(PortableArgument(OptionsValue.CompileArgs[++ArgumentIndex]));
		}
		else if (Argument.rfind("-D", 0) == 0 || Argument.rfind("/D", 0) == 0) { ++DefineCount; SafeDefines.push_back(PortableArgument(Argument.substr(2))); }
	}
	std::vector<std::string> CompileArgumentSemantics;
	for (size_t ArgumentIndex = 0; ArgumentIndex < OptionsValue.CompileArgs.size(); ++ArgumentIndex)
	{
		const std::string& Argument = OptionsValue.CompileArgs[ArgumentIndex];
		if (IsIncludeOption(Argument))
		{
			CompileArgumentSemantics.emplace_back("include-paths");
			if (ArgumentIndex + 1 < OptionsValue.CompileArgs.size())
			{
				CompileArgumentSemantics.emplace_back("include-paths");
				++ArgumentIndex;
			}
		}
		else if (IsJoinedIncludeOption(Argument)) { CompileArgumentSemantics.emplace_back("include-paths"); }
		else if (Argument == "-D" || Argument == "/D")
		{
			CompileArgumentSemantics.emplace_back("defines");
			if (ArgumentIndex + 1 < OptionsValue.CompileArgs.size())
			{
				CompileArgumentSemantics.emplace_back("defines");
				++ArgumentIndex;
			}
		}
		else { CompileArgumentSemantics.emplace_back(SemanticCategory(Argument)); }
	}
	if (CompileArgumentSemantics.empty() || CompileArgumentSemantics.size() != OptionsValue.CompileArgs.size())
	{
		std::cerr << "compile argument semantic categories are incomplete\n";
		return 11;
	}
	std::ofstream Output(OptionsValue.Output, std::ios::binary);
	if (!Output) { std::cerr << "cannot open output\n"; return 5; }
	Output << "{\"contract\":{\"schemaVersion\":1,\"frontendVersion\":\"header-libclang-v1\",\"toolVersion\":" << Json(OptionsValue.ToolVersion)
		<< ",\"toolSha256\":" << Json(OptionsValue.ToolSha256) << ",\"digestVerification\":\"external-required\",\"engineProfile\":" << Json(OptionsValue.EngineProfile)
		<< ",\"targetModule\":" << Json(OptionsValue.TargetModule)
		<< ",\"declaringModule\":" << Json(OptionsValue.DeclaringModule)
		<< ",\"target\":" << Json(OptionsValue.Target) << ",\"platform\":" << Json(OptionsValue.Platform) << ",\"config\":" << Json(OptionsValue.Config)
		<< ",\"engineProvenance\":" << Json(OptionsValue.EngineProvenance) << ",\"ubtProvenance\":" << Json(OptionsValue.UbtProvenance)
		<< ",\"inputDigest\":" << Json(OptionsValue.InputDigest) << ",\"compileCommand\":" << Json(OptionsValue.CompileCommand)
		<< ",\"compileCommandDigest\":" << Json(OptionsValue.CompileCommandDigest) << ",\"compileCommandMatchCount\":1"
		<< ",\"headerPath\":" << Json(PortableHeader) << ",\"compileArguments\":[";
	for (size_t Index = 0; Index < OptionsValue.CompileArgs.size(); ++Index) { if (Index != 0) Output << ','; Output << Json(PortableArgument(OptionsValue.CompileArgs[Index])); }
	Output << "],\"compileArgumentSemantics\":[";
	for (size_t Index = 0; Index < CompileArgumentSemantics.size(); ++Index) { if (Index != 0) Output << ','; Output << Json(CompileArgumentSemantics[Index]); }
	Output << "],\"includePathCount\":" << IncludePathCount << ",\"defineCount\":" << DefineCount << ",\"includePaths\":[";
	for (size_t Index = 0; Index < SafeIncludePaths.size(); ++Index) { if (Index != 0) Output << ','; Output << Json(SafeIncludePaths[Index]); }
	Output << "],\"defines\":[";
	for (size_t Index = 0; Index < SafeDefines.size(); ++Index) { if (Index != 0) Output << ','; Output << Json(SafeDefines[Index]); }
	Output << "],\"compileArgumentCount\":" << OptionsValue.CompileArgs.size() << "},\"symbols\":[";
	for (size_t Index = 0; Index < Symbols.size(); ++Index) { if (Index != 0) Output << ','; WriteSymbol(Output, Symbols[Index]); }
	Output << "],\"inheritanceEdges\":[";
	for (size_t Index = 0; Index < InheritanceEdges.size(); ++Index) { if (Index != 0) Output << ','; WriteInheritanceEdge(Output, InheritanceEdges[Index]); }
	Output << "],\"typeFacets\":[";
	for (size_t Index = 0; Index < TypeFacets.size(); ++Index) { if (Index != 0) Output << ','; WriteTypeFacet(Output, TypeFacets[Index]); }
	Output << "],\"includedHeaders\":[";
	for (size_t Index = 0; Index < Inclusions.Headers.size(); ++Index) { if (Index != 0) Output << ','; Output << Json(Inclusions.Headers[Index]); }
	Output << "],\"cacheDependencies\":[";
	for (size_t I = 0; I < CacheDependencies.size(); ++I) { if (I) Output << ','; Output << Json(CacheDependencies[I]); }
	Output << "]}\n";
	return Output.good() ? 0 : 6;
}
