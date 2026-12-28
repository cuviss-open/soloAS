# SPDX-License-Identifier: MPL-2.0
"""BuildTool regression checks for native plain value generation."""
import pathlib
import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
from types import SimpleNamespace

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / 'Tools/HeaderCollector'))
import plain_values as pv
import generate_tests as gt
import module_collect as mc
import project_selection as ps
import module_exports as exports
import project_bindings as host


def record(name, **changes):
    value = dict(kind='type', canonicalName=name, declarationKind='StructDecl',
                 declaringModule='PlainFixture', overloadKey=name, headerPath='Source/PlainFixture/Public/Plain.h',
                 access='public', definition=True, targetAvailability=['Editor', 'Game'],
                 plainCompilerProof=dict(version=1, complete=True, destruct=True, default=True,
                                         copy=True, assign=True, fields=True))
    return dict(value, **changes)


def member(owner, name, declaration_kind='CXXMethod', **changes):
    value = dict(kind='method', canonicalName=owner+'::'+name, owner=owner,
        declarationKind=declaration_kind, declaringModule='PlainFixture', overloadKey=owner+'::'+name+'()',
        headerPath='Source/PlainFixture/Public/Plain.h', access='public',
        targetAvailability=['Editor', 'Game'], linkEvidence={'status': 'exported'},
        returnType={'canonicalName': 'int', 'sourceSpelling': 'int'}, parameters=[], inline=True,
        exported=False, static=False, virtual=False, templateDependent=False, reflectionKind='',
        constMethod=False, bitField=False, plainConstructorProven=True)
    return dict(value, **changes)


def report(*symbols, existing=()):
    return dict(symbols=list(symbols), runtimeTypeDirectory={'nativeTypeNames': list(existing)})


class PlainValueTests(unittest.TestCase):
    def test_unknown_target_availability_never_emits_or_checks_support_dependencies(self):
        for availability in (None, [], 'missing'):
            with self.subTest(availability=availability):
                symbol = member('FProbe', 'Query', targetAvailability=availability)
                if availability == 'missing':
                    del symbol['targetAvailability']
                args = SimpleNamespace(project_module='PlainFixture', project_family='Runtime',
                    dependency_owners=object(), dependency_results={})
                with mock.patch.object(ps, 'binding_dependencies', side_effect=AssertionError('unproved target')):
                    self.assertFalse(gt.project_emission_symbol(symbol, args))
                    skipped = gt.project_support_dependencies(symbol, args, [])
                self.assertEqual(skipped, [{'type': symbol['headerPath'], 'reason': 'target-availability-unknown'}])
                self.assertEqual(args.dependency_results[mc.identity(symbol)][1]['target'], 'Game')
                self.assertIn(skipped[0]['reason'], host.GAME_STATIC_EXCLUSION_REASONS)
                self.assertEqual(symbol['targetExclusions']['Game']['reason'], skipped[0]['reason'])

    def test_game_only_missing_definition_rejects_support_without_losing_link_reason(self):
        symbol = member('FProbe', 'Query', inline=False,
            headerPath='Engine/Source/Runtime/Engine/Public/Fixture.h', targetAvailability=['Game'],
            gameLinkEvidence={'status': 'not-defined', 'reason': 'game-symbol-not-defined'})
        mc.restrict_game_native_links(report(symbol))
        self.assertIsNone(symbol['targetAvailability'])
        args = SimpleNamespace(project_module='PlainFixture', project_family='Runtime',
                               dependency_owners=object(), dependency_results={})
        self.assertFalse(gt.project_emission_symbol(symbol, args))
        self.assertEqual(gt.project_support_dependencies(symbol, args, [])[0]['reason'], 'target-availability-unknown')
        self.assertEqual(symbol['targetExclusions']['Game']['reason'], 'game-symbol-not-defined')

    def test_game_missing_definition_restricts_only_game_despite_editor_export(self):
        with tempfile.TemporaryDirectory() as tmp:
            owner = record('FSoftSkinVertex')
            header = 'Engine/Source/Runtime/Engine/Public/SkeletalMeshTypes.h'
            missing = member('FSoftSkinVertex', 'GetMaximumWeight', inline=False, exported=True, headerPath=header,
                gameLinkEvidence={'scope':'installed-precompiled-module', 'status':'not-defined'})
            present = member('FSoftSkinVertex', 'RuntimeQuery', inline=False, exported=True, headerPath=header,
                gameLinkEvidence={'scope':'installed-precompiled-module', 'status':'defined'})
            unknown = member('FSoftSkinVertex', 'UnknownQuery', inline=False, exported=True, headerPath=header,
                gameLinkEvidence={'scope':'installed-precompiled-module', 'status':'unknown'})
            document = report(owner, missing, present, unknown)
            failures = mc.restrict_game_native_links(document)
            self.assertIn(mc.identity(missing), failures)
            self.assertNotIn(mc.identity(present), failures)
            self.assertEqual(missing['targetAvailability'], ['Editor'])
            self.assertEqual(unknown['targetAvailability'], ['Editor'])
            self.assertEqual(present['targetAvailability'], ['Editor','Game'])
            self.assertEqual(missing['linkEvidence']['status'], 'exported')
            self.assertNotIn('nativeLinkRejection', missing)
            self.assertNotIn(mc.identity(missing), mc.external_native_link_rejections(document, pathlib.Path(tmp)))

    def test_game_out_of_line_entries_require_game_definitions_for_all_four_missing_apis(self):
        entries = []
        for name in ('FSoftSkinVertex::GetMaximumWeight',
                     'FStaticResolutionFractionHeuristic::FUserSettings::EditorOverridePIESettings',
                     'UStaticMesh::HasAnyDependenciesCompiling', 'UTexture2D::GetImportedSize'):
            owner, _, method_name = name.rpartition('::')
            entries.append(member(owner, method_name, inline=False, exported=True,
                headerPath='Engine/Source/Runtime/Engine/Public/Fixture.h',
                gameLinkEvidence={'headerDefinition':False, 'status':'not-defined', 'reason':'game-symbol-not-defined'}))
        failures = mc.restrict_game_native_links(report(*entries))
        self.assertEqual(set(failures), {mc.identity(s) for s in entries})
        self.assertTrue(all(s['targetAvailability'] == ['Editor'] for s in entries))
        self.assertTrue(all(s['linkEvidence']['status'] == 'exported' for s in entries))

    def test_game_inline_curves_ignore_editor_only_make_color_body(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            header = 'Engine/Source/Runtime/Engine/Public/Animation/AnimCurveTypes.h'
            path = root/header
            path.parent.mkdir(parents=True)
            path.write_text('FAnimCurveBase() {\n#if WITH_EDITORONLY_DATA\n Color = MakeColor(CurveName);\n#endif\n}\n')
            entries = [member(owner, owner, declaration_kind='Constructor', kind='constructor',
                inline=True, definition=True, headerPath=header, line=1,
                gameLinkEvidence={'headerInline':True, 'headerDefinition':False, 'status':'not-defined'})
                for owner in ('FAnimCurveBase', 'FFloatCurve', 'FVectorCurve', 'FTransformCurve')]
            make_color = member('FAnimCurveBase', 'MakeColor', inline=False, exported=True,
                headerPath=header, targetAvailability=['Editor'],
                gameLinkEvidence={'headerDefinition':False, 'status':'not-defined'})
            with mock.patch.object(mc, 'external_native_link_rejections', side_effect=AssertionError('raw body is not Game evidence')):
                failures = mc.restrict_game_native_links(report(*entries, make_color))
            self.assertEqual(failures, {})
            self.assertTrue(all(s['targetAvailability'] == ['Editor','Game'] for s in entries))

    def test_native_aliases_use_the_proven_canonical_shape(self):
        owner = 'NavMeshMemory::FNavigationMemoryStat::ForAnyElementType'
        for alias in ('SizeType', 'FBase::SizeType', 'FOuter::FInner::SizeType', 'Audio::FDeviceId'):
            with self.subTest(alias=alias):
                value = dict(sourceSpelling=alias, canonicalName='int')
                self.assertEqual(gt.native_cpp_type(value, owner), 'int')
                self.assertEqual(gt.script_type(pv.canonical_scalar_shape(value)), 'int')
        self.assertEqual(gt.native_cpp_type(dict(sourceSpelling='const SizeType&',
                                                canonicalName='const int &'), owner), 'const int&')
        self.assertEqual(gt.native_cpp_type(dict(sourceSpelling='TArray<SizeType>',
                                                canonicalName='TArray<int>'), owner), 'TArray<int>')
        self.assertEqual(gt.native_cpp_type(dict(sourceSpelling='const TArray<const SizeType*>&',
                                                canonicalName='const TArray<const int *> &'), owner),
                         'const TArray<const int*>&')
        self.assertEqual(gt.native_cpp_type(dict(sourceSpelling='ElementType',
                                                canonicalName='Example::FElement'), owner), 'Example::FElement')
        self.assertEqual(gt.native_cpp_type(dict(sourceSpelling='VectorType',
                                                canonicalName='UE::Math::TVector<double>'), owner),
                         'UE::Math::TVector<double>')
        self.assertEqual(gt.native_cpp_type(dict(sourceSpelling='const FVector&',
                                                canonicalName='const UE::Math::TVector<double>&'), owner, {'FVector'}),
                         'const FVector&')
        self.assertEqual(gt.native_cpp_type(dict(sourceSpelling='Nested', canonicalName='Example::Nested'),
                                           'Example', {'Example::Nested'}), 'Example::Nested')

    def test_final_script_spelling_is_the_admission_shape(self):
        alias = {'canonicalName':'unsigned int','sourceSpelling':'Audio::FDeviceId'}
        value = report(record('FAudio'), member('FAudio','Device','FieldDecl',kind='data-member',returnType=alias))
        self.assertEqual(gt.script_type(alias, runtime_types=mc.registered_runtime_types(value)), 'uint')
        script, checks = pv.script_type_plan(alias, 'FAudio', value)
        self.assertEqual(script, 'uint')
        self.assertEqual(checks[-1]['type'], script)
        query=member('FAudio','ReadDevice',returnType=alias)
        value['symbols'].append(query)
        pv.prepare(value)
        self.assertEqual(query['reason'],'generated-plain-native-method')
        with tempfile.TemporaryDirectory() as directory:
            options=SimpleNamespace(project_report=value,output=pathlib.Path(directory)/'Alias.cpp')
            pv.emit(options)
            self.assertIn('Property("uint Device"', options.output.read_text())
            self.assertNotIn('Audio::FDeviceId Device', options.output.read_text())

    def test_template_signatures_validate_family_identity_and_real_capabilities(self):
        subtype = record('FNoDefault')
        subtype['plainCompilerProof']['default'] = False
        fields = [member('FOwner', name, 'FieldDecl', kind='data-member', returnType={'canonicalName': spelling})
            for name, spelling in [('Values','TArray<FNoDefault>'),('Optional','TOptional<FNoDefault>'),
                ('Shared','TSharedPtr<FString>'),('Unique','TUniquePtr<TArray<int>>'),
                ('Weak','TOptional<TWeakPtr<FNoDefault>>'),('Existing','TArray<FExisting>')]]
        value=report(record('FOwner'), subtype, *fields, existing=['FString','FExisting'])
        value['runtimeTypeDirectory']['scriptTemplateFamilies']={'TArray':1,'TOptional':1,'TMap':2}
        with tempfile.TemporaryDirectory() as directory:
            options=SimpleNamespace(project_report=value,output=pathlib.Path(directory)/'Templates.cpp')
            skipped=pv.emit(options);text=options.output.read_text()
        self.assertEqual({r['symbol'] for r in skipped if 'script-template' in r['reason']},
                         {mc.identity(f) for f in fields[2:5]})
        self.assertIn('AutoBindPlainUsageReady(Engine, "FExisting", nullptr, 1u)',text)
        self.assertEqual(sum(r['reason']=='plain-container-subtype-lifecycle-unavailable' for r in skipped),2)
        self.assertNotIn('offsetof(FOwner, Values)',text)
        self.assertIn('AutoBindPlainLifecycle<FNoDefault, false, true, true>',text)
        self.assertLess(text.index('AutoBindPlainTemplateReady(Engine, "TArray", 1)'),
                        text.index('Property("TArray<FExisting> Existing"'))
        # Metadata family facts are also checked against the actual VM flags.
        self.assertIn('Type->GetFlags() & asOBJ_TEMPLATE',text)
        self.assertIn('Type->GetSubTypeCount() == Arity',text)
        self.assertIn('Usage.CanBeTemplateSubType() && Usage.CanConstruct()',text)
        self.assertIn('Usage.CanHashValue() && Usage.CanCompare()',text)
        self.assertIn('RecordGeneratedBindingSkip',text)
        value['runtimeTypeDirectory']['scriptTemplateFamilies']['TArray']=2
        with self.assertRaises(gt.UnsupportedScriptType):
            pv.script_type_plan({'canonicalName':'TArray<int>'},'',value)

    def test_reported_field_and_method_registration_shapes_are_local(self):
        cases=[('FSubLevelStatus','ActorMapToCount','TMap<FName, FSubLevelActorDetails>'),
            ('FHandleToCmdIndex','HandleToCmdIndex','TUniquePtr<TArray<FHandleToCmdIndex>>'),
            ('FKismetCompilerOptions','OutCppSourceCode','TSharedPtr<FString>'),
            ('FKismetCompilerOptions','OutHeaderSourceCode','TSharedPtr<FString>'),
            ('FPageTopology','MipInfo','TArray<UE::SVT::FPageTopology::FMip>'),
            ('FRuntimeSkinWeightProfileData','OverridesInfo_DEPRECATED','TArray<FRuntimeSkinWeightProfileData::FSkinWeightOverrideInfo>'),
            ('FRegisterWorldAssetStreamingParams','HLODWorldAssetDescs','TArray<UWorldPartition::FRegisterWorldAssetStreamingParams::FWorldAssetDesc>'),
            ('FPhysicsReplicationAsyncInput','InputData','TArray<FPhysicsRepAsyncInputData>'),
            ('FPrecomputedInstanceSpatialHashData','Hashes','TArray<FInstanceSceneDataBuffers::FCompressedSpatialHashItem>'),
            ('FQuantizationAsyncInput','Adds','TArray<FQuantizationAsyncInput::FAdd>'),
            ('FQuantizedLightmapData','Data','TArray<FLightMapCoefficients>'),
            ('FNetworkPhysicsSettingsAsyncInput','Settings_Internal','TOptional<TWeakPtr<FNetworkPhysicsSettingsData>>'),
            ('FNetworkPhysicsSettingsAsyncInput','Settings','TOptional<FNetworkPhysicsSettingsAsync>'),
            ('FSoundGeneratorInitParams','AudioDeviceID','Audio::FDeviceId'),
            ('FCachedAudioStreamingManagerParams','Caches','TArray<FCachedAudioStreamingManagerParams::FCacheDimensions>'),
            ('FBuildRawPoseScratchArea','VirtualBoneCompactPoseData','TArray<FVirtualBoneCompactPoseData>')]
        dependencies=['FSubLevelActorDetails','UE::SVT::FPageTopology::FMip',
            'FRuntimeSkinWeightProfileData::FSkinWeightOverrideInfo',
            'UWorldPartition::FRegisterWorldAssetStreamingParams::FWorldAssetDesc',
            'FPhysicsRepAsyncInputData','FInstanceSceneDataBuffers::FCompressedSpatialHashItem',
            'FQuantizationAsyncInput::FAdd','FLightMapCoefficients','FNetworkPhysicsSettingsData',
            'FNetworkPhysicsSettingsAsync','FCachedAudioStreamingManagerParams::FCacheDimensions','FVirtualBoneCompactPoseData']
        owners=sorted({owner for owner,_,_ in cases}|{'FShaderCompilerStats'})
        records=[record(name) for name in owners+dependencies]
        unavailable={'FSubLevelActorDetails','FPhysicsRepAsyncInputData','FLightMapCoefficients',
                     'FNetworkPhysicsSettingsAsync','FVirtualBoneCompactPoseData'}
        for r in records:
            if r['canonicalName'] in unavailable:r['plainCompilerProof']['default']=False
        fields=[member(owner,name,'FieldDecl',kind='data-member',returnType={
            'canonicalName':'unsigned int' if spelling=='Audio::FDeviceId' else spelling,'sourceSpelling':spelling})
            for owner,name,spelling in cases]
        method=member('FShaderCompilerStats','ToJson',returnType={'canonicalName':'TSharedPtr<FJsonObject>'})
        value=report(*records,*fields,method,existing=['FName','FString','FJsonObject'])
        value['runtimeTypeDirectory'].update(scriptTemplateFamilies={'TArray':1,'TMap':2,'TOptional':1},equalityTypeNames=['FName'])
        pv.prepare(value)
        self.assertEqual(method['reason'],'script-template-family-not-registered')
        with tempfile.TemporaryDirectory() as directory:
            options=SimpleNamespace(project_report=value,plain_records=pv.candidates(dict(value,generatedPlainTypeNames=[]))[0],output=pathlib.Path(directory)/'Failures.cpp')
            skipped=pv.emit(options);text=options.output.read_text()
        rejected={r['symbol']:r['reason'] for r in skipped}
        expected_rejected={1,2,3,0,7,10,11,12,15}
        self.assertEqual({i for i,f in enumerate(fields) if mc.identity(f) in rejected},expected_rejected)
        self.assertIn('Property("uint AudioDeviceID"',text)
        self.assertIn('Property("TArray<UE::SVT::FPageTopology::FMip> MipInfo"',text)
        self.assertIn('FAngelscriptType::Register(Binds, new TAutoBindPlainType<T, Default, Copy, Assign>(NativeName));',text)
        self.assertTrue(all('AutoBindDeclarePlain<'+name in text for name in owners))

    def test_template_method_guard_precedes_signature_parsing_and_records_skip(self):
        method=member('FOwner','ToJson',returnType={'canonicalName':'TSharedPtr<FJsonObject>'})
        value=report(record('FOwner'),method,existing=['FJsonObject'])
        value['runtimeTypeDirectory'].update(scriptTemplateFamilies={'TSharedPtr':1},ownedValueTypeNames=['FJsonObject'])
        pv.prepare(value)
        self.assertEqual(method['reason'],'generated-plain-native-method')
        for symbol in value['symbols']:symbol.setdefault('disposition','unsupported')
        with tempfile.TemporaryDirectory() as directory:
            options=SimpleNamespace(project_report=value,output=pathlib.Path(directory)/'Direct.cpp')
            gt.emit_direct(options);text=options.output.read_text()
        callback=text.split('Bind_AutoBindDirectCandidates_',1)[1]
        self.assertLess(callback.index('AutoBindPlainTemplateReady(Engine, "TSharedPtr", 1)'),
                        callback.index('Binds.Method("TSharedPtr<FJsonObject> ToJson()"'))
        self.assertIn('plain-script-type-or-capability-unavailable',text)
        self.assertIn('RecordGeneratedBindingSkip',text)

    def test_qualified_helpers_alias_identity_and_short_name_collision(self):
        for names, alias in [(['MIR::FShadingModel','Outer::Nested::FLeaf'],True),
                             (['Left::FThing','Right::FThing'],False)]:
            with self.subTest(names=names), tempfile.TemporaryDirectory() as directory:
                value=report(*[record(n) for n in names],record('FOwner'))
                value['symbols'].append(member('FOwner','Item','FieldDecl',kind='data-member',
                    returnType={'canonicalName':names[0]}))
                options=SimpleNamespace(project_report=value,output=pathlib.Path(directory)/'Names.cpp')
                skipped=pv.emit(options);text=options.output.read_text()
                for name in names:
                    namespace,_,short=name.rpartition('::')
                    self.assertIn('FNamespace Push("__Evt_PushArgument__'+namespace+'")',text)
                    self.assertIn('FNamespace PushRef("__Evt_PushArgumentRef__'+namespace+'")',text)
                    self.assertIn('AutoBindDeclarePlain<'+name,text)
                    self.assertNotIn('RegisterAlias(',text)
                if alias:
                    self.assertIn('FAngelscriptType::Register(Binds, new TAutoBindPlainType<T, Default, Copy, Assign>(NativeName));',text)
                    self.assertIn('Usage.GetAngelscriptTypeName() != ExpectedName',text)
                    self.assertFalse(skipped)
                else:
                    self.assertEqual(skipped[0]['reason'],'plain-subtype-short-name-collision')
                    self.assertNotIn('offsetof(FOwner, Item)',text)
        occupied=report(record('New::FName'),existing=['FName'])
        self.assertNotIn('New::FName',pv.script_context(occupied)[2])

    def test_all_shards_complete_lifecycle_before_template_members(self):
        values=[record('F%02dValue'%i) for i in range(32)]+[record('Scope::FElement')]
        field=member('F00Value','ActorClasses','FieldDecl',kind='data-member',
            returnType={'canonicalName':'TArray<TSubclassOf<AActor>>'})
        cross=member('F00Value','OtherShard','FieldDecl',kind='data-member',
            returnType={'canonicalName':'TArray<Scope::FElement>'})
        value=report(*values,field,cross,existing=['AActor'])
        value['runtimeTypeDirectory'].update(scriptTemplateFamilies={'TArray':1,'TSubclassOf':1},nativeObjectTypeNames=['AActor'])
        with tempfile.TemporaryDirectory() as directory:
            options=SimpleNamespace(project_report=value,output=pathlib.Path(directory)/'Shards.cpp')
            self.assertFalse(pv.emit(options))
            shards=sorted(pathlib.Path(directory).glob('*-shard-*.cpp'))
            self.assertEqual(len(shards),2)
            for path in shards:
                text=path.read_text()
                self.assertIn('EOrder::Early + 3',text)
                self.assertIn('EOrder::Late + 19000',text)
                life=text.split('Bind_AutoBindPlainLifecycle(',1)[1].split('Bind_AutoBindPlainMembers(',1)[0]
                self.assertNotIn('.Property(',life)
                self.assertNotIn('AutoBindPlainConstructor<',life)
            owner=shards[0].read_text()
            self.assertLess(owner.index('EOrder::Late + 19000'),owner.index('Property("TArray<TSubclassOf<AActor>> ActorClasses"'))
            self.assertIn('AutoBindPlainUsageReady(Engine, "Scope::FElement", TEXT("Scope::FElement"), 1u)',owner)

    def test_unproved_global_dependencies_disable_operations_not_the_value_type(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            path = root / 'Source/PlainFixture/Public/Plain.h'
            path.parent.mkdir(parents=True)
            path.write_text("""struct Value {
 int field = N::Hidden;
 int Read() { return N::Hidden; }
 int Safe() { return 1; }
 Value(int v) : field(v) {}
};
""")
            def reference(status):
                return dict(canonicalName='N::Hidden', mangledName='?Hidden@N@@3HA',
                            headerPath='Other.h', linkEvidence={'status': status})
            for status in ['not-exported', 'not-linkable', 'unknown', 'exported']:
                with self.subTest(status=status):
                    value = record('Value')
                    field = member('Value', 'field', 'FieldDecl', kind='data-member', line=2,
                                   variableReferences=[reference(status)])
                    reader = member('Value', 'Read', line=3, variableReferences=[reference(status)])
                    safe = member('Value', 'Safe', line=4)
                    document = report(value, field, reader, safe)
                    failures = mc.external_native_link_rejections(document, root)
                    self.assertNotIn(mc.identity(value), failures)
                    self.assertEqual(pv.candidates(document)[0], [value])
                    self.assertEqual(pv.lifecycle_flags(value, [field, reader, safe]),
                                     [status == 'exported', True, True])
                    self.assertEqual(mc.identity(reader) in failures, status != 'exported')
                    self.assertNotIn(mc.identity(safe), failures)
                    pv.prepare(document)
                    options = SimpleNamespace(project_report=document, plain_records=[value],
                        external_link_rejections=failures, output=root/'generated.cpp')
                    skipped = pv.emit(options)
                    emitted = options.output.read_text()
                    flags = 'true, true, true' if status == 'exported' else 'false, true, true'
                    self.assertIn('AutoBindPlainLifecycle<Value, ' + flags + '>', emitted)
                    self.assertIn('offsetof(Value, field)', emitted)
                    self.assertEqual(any(row.get('capability') == 'default' for row in skipped),
                                     status != 'exported')

    def test_exported_non_plain_api_default_argument_still_requires_variable_link_proof(self):
        with tempfile.TemporaryDirectory() as directory:
            call = member('Existing', 'Call', inline=False, disposition='unsupported',
                variableReferences=[dict(canonicalName='Vars::Default', linkEvidence={'status':'unknown'})])
            document = report(call, existing=['Existing'])
            failures = mc.external_native_link_rejections(document, pathlib.Path(directory))
            self.assertEqual(failures[mc.identity(call)]['reason'], 'native-variable-reference-not-linkable')
            self.assertEqual(call['nativeLinkRejection'], failures[mc.identity(call)])

    def test_variable_reference_in_constructor_is_optional_but_destructor_is_required(self):
        for kind in ['Constructor', 'Destructor']:
            with self.subTest(kind=kind), tempfile.TemporaryDirectory() as directory:
                value = record('Value')
                operation = member('Value', 'Value' if kind == 'Constructor' else '~Value', kind,
                    variableReferences=[dict(canonicalName='N::Hidden', linkEvidence={'status':'not-exported'})])
                document = report(value, operation)
                failures = mc.external_native_link_rejections(document, pathlib.Path(directory))
                self.assertEqual(mc.identity(value) in failures, kind == 'Destructor')
                self.assertIn(mc.identity(operation), failures)
                if kind == 'Constructor':
                    self.assertEqual(pv.lifecycle_flags(value, [operation]), [False, True, True])

    def test_native_link_proof_filters_failed_consumer_samples(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            header = root / 'Source/PlainFixture/Public/Plain.h'
            header.parent.mkdir(parents=True)
            source = """struct FAssetRegistryModule {
 virtual void StartupModule();
};
struct AEFPerTrackCompressionCodec {
 virtual void ByteSwapIn();
};
namespace UE { namespace Anim { struct FAnimNotifyEndDataContext {
 static const int TypeName;
 FAnimNotifyEndDataContext() { (void)TypeName; }
}; } }
struct Safe {
 Safe() {}
 int Read() { return 1; }
};
"""
            header.write_text(source)
            registry = record('FAssetRegistryModule')
            codec = record('AEFPerTrackCompressionCodec')
            context = record('UE::Anim::FAnimNotifyEndDataContext')
            safe = record('Safe')
            virtuals = [member(registry['canonicalName'], 'StartupModule', inline=False,
                               virtual=True, line=2, linkEvidence={'status': 'not-exported'}),
                        member(codec['canonicalName'], 'ByteSwapIn', inline=False,
                               virtual=True, line=5, linkEvidence={'status': 'not-exported'})]
            data = member(context['canonicalName'], 'TypeName', 'VarDecl', kind='data-member',
                          static=True, definition=False, inline=False, line=8,
                          linkEvidence={'status': 'not-exported'})
            constructor = member(context['canonicalName'], 'FAnimNotifyEndDataContext',
                                 'Constructor', kind='constructor', line=9)
            safe_ctor = member('Safe', 'Safe', 'Constructor', kind='constructor', line=12)
            safe_method = member('Safe', 'Read', line=13)
            document = report(registry, codec, context, safe, *virtuals, data,
                              constructor, safe_ctor, safe_method)
            rejected = mc.external_native_link_rejections(document, root)
            for value in [registry, codec, context]:
                self.assertEqual(rejected[mc.identity(value)]['reason'],
                                 'plain-native-dependency-not-linkable')
            accepted, reasons = pv.candidates(document)
            self.assertEqual([s['canonicalName'] for s in accepted], ['Safe'])
            self.assertEqual(len(reasons), 3)
            pv.prepare(document)
            self.assertEqual(document['generatedPlainTypeNames'], ['Safe'])
            # Existing direct emitters consume these same rejection identities.
            for value in virtuals + [constructor]:
                self.assertIn(mc.identity(value), rejected)

    def test_plain_inline_receiver_and_member_lifecycle_require_native_exports(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            header = root / 'Source/PlainFixture/Public/Plain.h'
            header.parent.mkdir(parents=True)
            header.write_text("""struct FType {
 int GetNumComponents();
 FType();
};
struct FStructField {
 FType Type;
 int GetNumComponents() { return Type.GetNumComponents(); }
};
""")
            native = record('FType')
            outer = record('FStructField')
            hidden = member('FType', 'GetNumComponents', inline=False, line=2,
                            linkEvidence={'status': 'not-exported'})
            constructor = member('FType', 'FType', 'Constructor', kind='constructor',
                                 inline=False, line=3, linkEvidence={'status': 'not-exported'})
            field = member('FStructField', 'Type', 'FieldDecl', kind='data-member', line=6,
                           returnType={'canonicalName': 'FType'})
            reader = member('FStructField', 'GetNumComponents', line=7)
            document = report(native, outer, hidden, constructor, field, reader)
            rejected = mc.external_native_link_rejections(document, root)
            self.assertEqual(rejected[mc.identity(reader)]['reason'], 'native-inline-reference-not-linkable')
            self.assertEqual(rejected[mc.identity(outer)]['dependency'], 'FType::FType')
            self.assertFalse(pv.candidates(document)[0])
            # UniquePtr-like owning fields retain the element lifecycle dependency.
            outer.pop('plainLinkRejection')
            native.pop('plainLinkRejection')
            field['returnType'] = {'canonicalName': 'TUniquePtr<FType>'}
            repeated = mc.external_native_link_rejections(document, root)
            self.assertEqual(repeated[mc.identity(outer)]['dependency'], 'FType::FType')

    def test_remaining_static_initializer_macro_and_qualified_field_dependencies(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            header = root / 'Source/PlainFixture/Public/Plain.h'
            header.parent.mkdir(parents=True)
            header.write_text("""class FMarkerTickContext {
public:
 static const int DefaultMarkerNames;
 FMarkerTickContext() : ValidMarkers(&DefaultMarkerNames) {}
 const int* ValidMarkers;
};
BEGIN_GLOBAL_SHADER_PARAMETER_STRUCT(FParameters, ENGINE_API)
END_GLOBAL_SHADER_PARAMETER_STRUCT()
class FDefaultMobileReflectionCaptureUniformBuffer {
public:
 virtual void InitRHI();
};
namespace UE { namespace Net {
class FDefaultFaultHandler {
 virtual void HandleNetResult();
};
struct FNetConnectionFaultRecovery {
 FDefaultFaultHandler DefaultFaultHandler;
};
} }
""")
            marker = record('FMarkerTickContext', line=1)
            uniform = record('FDefaultMobileReflectionCaptureUniformBuffer',
                             declarationKind='ClassDecl', line=9)
            fault = record('UE::Net::FDefaultFaultHandler', declarationKind='ClassDecl', line=14)
            recovery = record('UE::Net::FNetConnectionFaultRecovery', line=17)
            symbols = [marker, uniform, fault, recovery,
                member(marker['canonicalName'], 'DefaultMarkerNames', 'VarDecl',
                       kind='data-member', static=True, definition=False, inline=False, line=3,
                       linkEvidence={'status': 'not-exported'}),
                member(marker['canonicalName'], 'FMarkerTickContext', 'Constructor',
                       kind='constructor', line=4),
                member(marker['canonicalName'], 'ValidMarkers', 'FieldDecl', kind='data-member',
                       line=5, returnType={'canonicalName': 'const int *', 'pointer': True}),
                member(uniform['canonicalName'], 'InitRHI', virtual=True, inline=False, line=11,
                       linkEvidence={'status': 'unknown'}),
                member(fault['canonicalName'], 'HandleNetResult', virtual=True, inline=False,
                       access='private', line=15, linkEvidence={'status': 'not-exported'}),
                member(recovery['canonicalName'], 'DefaultFaultHandler', 'FieldDecl',
                       kind='data-member', line=18, returnType={
                           'canonicalName': 'UE::Net::FDefaultFaultHandler',
                           'sourceSpelling': 'FDefaultFaultHandler'})]
            document = report(*symbols)
            rejected = mc.external_native_link_rejections(document, root)
            self.assertEqual(rejected[mc.identity(marker)]['dependency'],
                             'DefaultMarkerNames')
            self.assertEqual(rejected[mc.identity(uniform)]['dependency'],
                             uniform['canonicalName']+'::InitRHI')
            self.assertEqual(rejected[mc.identity(recovery)]['dependency'],
                             fault['canonicalName']+'::HandleNetResult')
            self.assertEqual(len(pv.candidates(document)[0]), 0)
            # An exact negative export observation overrides an inherited API hint.
            uniform.pop('plainLinkRejection')
            symbols[7]['exported'] = True
            symbols[7]['linkEvidence'] = {'status': 'not-exported'}
            repeated = mc.external_native_link_rejections(document, root)
            self.assertIn(mc.identity(uniform), repeated)

    def test_only_owned_member_types_require_pointee_lifecycle(self):
        hidden = 'FHidden'
        safe = ['FHidden*', 'const FHidden&', 'FHidden *const[2]', 'TArray<FHidden*>',
                'TArray<TUniquePtr<FHidden>*>', 'TWeakPtr<FHidden>', 'TWeakObjectPtr<FHidden>',
                'TObjectPtr<FHidden>', 'TFunction<void(FHidden*, const FHidden&)>',
                'TFunction<FHidden(FHidden)>', 'std::function<void(FHidden*)>',
                'TDelegate<void(FHidden&)>']
        for spelling in safe:
            with self.subTest(spelling=spelling):
                self.assertNotIn(hidden, mc.plain_owned_field_types(spelling))
        for spelling in ['FHidden', 'FHidden[2]', 'TArray<FHidden>',
                         'TUniquePtr<FHidden>', 'TArray<TUniquePtr<FHidden>>']:
            with self.subTest(spelling=spelling):
                self.assertIn(hidden, mc.plain_owned_field_types(spelling))
        self.assertEqual(mc._template_parts('TFunction<void(FHidden*, int)>')[1], ['void(FHidden*, int)'])
        self.assertIn('FKey', mc.plain_owned_field_types('TMap<FKey, TFunction<void(FHidden*)>>'))
        self.assertNotIn(hidden, mc.plain_owned_field_types('TMap<FKey, TFunction<void(FHidden*)>>'))

    def test_actor_spawn_parameters_callback_is_not_an_owned_actor(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            header = root / 'Source/PlainFixture/Public/Plain.h'
            header.parent.mkdir(parents=True)
            header.write_text("""class AActor {
 virtual void Hidden();
};
struct FActorSpawnParameters {
 API FActorSpawnParameters();
 TFunction<void(AActor*)> CustomPreSpawnInitialization;
};
""")
            actor = record('AActor', line=1)
            params = record('FActorSpawnParameters', line=4)
            virtual = member('AActor', 'Hidden', virtual=True, inline=False, access='private',
                             line=2, linkEvidence={'status': 'not-exported'})
            constructor = member('FActorSpawnParameters', 'FActorSpawnParameters', 'Constructor',
                                 kind='constructor', inline=False, line=5)
            callback = member('FActorSpawnParameters', 'CustomPreSpawnInitialization', 'FieldDecl',
                              kind='data-member', line=6, returnType={
                                  'canonicalName': 'TFunction<void (AActor *)>'})
            document = report(actor, params, virtual, constructor, callback)
            rejected = mc.external_native_link_rejections(document, root)
            self.assertIn(mc.identity(actor), rejected)
            self.assertNotIn(mc.identity(params), rejected)
            self.assertIn(params, pv.candidates(document)[0])
            params.pop('plainLinkRejection', None)
            callback['returnType'] = {'canonicalName': 'TUniquePtr<AActor>'}
            owning = mc.external_native_link_rejections(report(actor, params, virtual, constructor, callback), root)
            self.assertIn(mc.identity(params), owning)

    def test_compiler_proof_is_required_and_failed_capabilities_are_disabled(self):
        value = record('FNative', plainCompilerProof=None)
        self.assertEqual(pv.candidates(report(value))[1][0]['reason'], 'plain-compiler-proof-missing')
        value = record('FNative')
        value['plainCompilerProof']['copy'] = False
        value['plainCompilerProof']['assign'] = False
        self.assertEqual(pv.lifecycle_flags(value, []), [True, False, False])
        value['plainCompilerProof']['complete'] = False
        self.assertEqual(pv.candidates(report(value))[1][0]['reason'], 'plain-incomplete-type')

    def test_public_pod_nontrivial_and_noncopyable_are_candidates(self):
        symbols = [record(n) for n in ['FPod', 'FTracked', 'FNoCopy']]
        symbols += [member('FTracked', '~FTracked', 'Destructor'),
                    member('FNoCopy', 'FNoCopy', 'Constructor', deleted=True,
                           parameters=[{'type': {'canonicalName': 'const FNoCopy &', 'reference': True}}])]
        accepted, rejected = pv.candidates(report(*symbols))
        self.assertEqual({s['canonicalName'] for s in accepted}, {'FPod', 'FTracked', 'FNoCopy'})
        self.assertEqual(rejected, [])
        self.assertEqual(pv.lifecycle_flags(symbols[2], symbols[4:]), [False, False, True])

    def test_default_argument_constructor_requires_its_own_link_proof(self):
        default = member('FNative', 'FNative', 'Constructor', defaultConstructor=True,
            inline=False, linkEvidence={'status': 'not-exported'},
            parameters=[{'type': {'canonicalName': 'int'}}])
        other = member('FNative', 'FNative', 'Constructor', parameters=[{'type': {'canonicalName': 'float'}}])
        self.assertFalse(pv.lifecycle_flags(record('FNative'), [default, other])[0])
        default['linkEvidence']['status'] = 'exported'
        self.assertTrue(pv.lifecycle_flags(record('FNative'), [default, other])[0])

    def test_copy_constructor_with_defaulted_extra_parameter_requires_link_proof(self):
        constructor = member('FNative', 'FNative', 'Constructor', copyConstructor=True,
            inline=False, linkEvidence={'status': 'not-exported'}, parameters=[
                {'type': {'canonicalName': 'const FNative &', 'reference': True}},
                {'type': {'canonicalName': 'int'}}])
        self.assertFalse(pv.lifecycle_flags(record('FNative'), [constructor])[1])
        constructor['linkEvidence']['status'] = 'exported'
        self.assertTrue(pv.lifecycle_flags(record('FNative'), [constructor])[1])

    def test_move_constructor_cannot_supply_missing_copy_link_proof(self):
        copy = member('FNative', 'FNative', 'Constructor', copyConstructor=True,
            inline=False, linkEvidence={'status': 'not-exported'},
            parameters=[{'type': {'canonicalName': 'const FNative &', 'reference': True}}])
        move = member('FNative', 'FNative', 'Constructor', copyConstructor=False,
            parameters=[{'type': {'canonicalName': 'FNative &&', 'reference': True}}])
        self.assertFalse(pv.lifecycle_flags(record('FNative'), [copy, move])[1])

    def test_by_value_assignment_requires_accessible_copy_constructor(self):
        copy = member('FNative', 'FNative', 'Constructor', copyConstructor=True,
            inline=False, linkEvidence={'status': 'not-exported'},
            parameters=[{'type': {'canonicalName': 'const FNative &', 'reference': True}}])
        assign = member('FNative', 'operator=', copyAssignment=True,
            parameters=[{'type': {'canonicalName': 'FNative'}}])
        self.assertEqual(pv.lifecycle_flags(record('FNative'), [copy, assign])[1:], [False, False])
        assign['parameters'][0]['type'] = {'canonicalName': 'const FNative &', 'reference': True}
        self.assertEqual(pv.lifecycle_flags(record('FNative'), [copy, assign])[1:], [False, True])

    def test_private_deleted_and_unlinked_destructors_reject_whole_type(self):
        for changes, reason in [({'access': 'private'}, 'plain-destructor-inaccessible'),
                                ({'deleted': True}, 'plain-destructor-inaccessible'),
                                ({'inline': False, 'linkEvidence': {'status': 'not-exported'}}, 'plain-destructor-not-linkable')]:
            accepted, rejected = pv.candidates(report(record('FHidden'), member('FHidden', '~FHidden', 'Destructor', **changes)))
            self.assertFalse(accepted)
            self.assertEqual(rejected[0]['reason'], reason)

    def test_templates_existing_and_reflected_types_are_not_registered(self):
        accepted, rejected = pv.candidates(report(record('FExisting'), record('TBox', templateDependent=True),
            record('FReflected', reflectionKind='USTRUCT'), existing=['FExisting']))
        self.assertFalse(accepted)
        self.assertEqual({s['reason'] for s in rejected}, {'existing-native-type-registration', 'template-not-instantiated'})

    def test_unproven_delegate_and_opaque_field_types_are_skipped(self):
        symbols = [record('FContainer')]
        for name, spelling in [('Event', 'TMulticastDelegate<void ( FGameplayAbilityTargetDataHandle , FGameplayTag)>'),
                               ('Opaque', 'FUnregistered')]:
            symbols.append(member('FContainer', name, 'FieldDecl', kind='data-member',
                returnType={'canonicalName': spelling, 'sourceSpelling': spelling}))
        symbols.append(member('FContainer', 'FContainer', 'Constructor', parameters=[{'type': {
            'canonicalName': 'FUnregistered', 'sourceSpelling': 'FUnregistered'}}]))
        value = report(*symbols)
        pv.prepare(value)
        with tempfile.TemporaryDirectory() as directory:
            options = SimpleNamespace(project_report=value, output=pathlib.Path(directory)/'Bindings.cpp')
            skipped = pv.emit(options)
            text = options.output.read_text()
        self.assertEqual([s['reason'] for s in skipped], ['plain-script-type-shape-unproven',
            'plain-field-type-registration-required', 'plain-field-type-registration-required'])
        self.assertNotIn('offsetof(FContainer, Event)', text)
        self.assertNotIn('FUnregistered>', text)

    def test_plain_fields_and_methods_preserve_runtime_enum_byte_width(self):
        enum = {'canonicalName': 'EPlainMode', 'sourceSpelling': 'EPlainMode', 'enumUnderlyingBytes': 4}
        field = member('FContainer', 'Mode', 'FieldDecl', kind='data-member', returnType=enum)
        query = member('FContainer', 'GetMode', returnType=enum)
        value = report(record('FContainer'), field, query, existing=['EPlainMode'])
        pv.prepare(value)
        self.assertEqual(query['reason'], 'plain-method-enum-width-unproven')
        with tempfile.TemporaryDirectory() as directory:
            options = SimpleNamespace(project_report=value, output=pathlib.Path(directory)/'Bindings.cpp')
            skipped = pv.emit(options)
            text = options.output.read_text()
        self.assertEqual(skipped[0]['reason'], 'plain-field-enum-width-unproven')
        self.assertNotIn('offsetof(FContainer, Mode)', text)

    def test_editor_field_on_shared_type_retains_target_guard(self):
        value = report(record('FShared'), member('FShared', 'EditorValue', 'FieldDecl', kind='data-member',
                       targetAvailability=['Editor']))
        pv.prepare(value)
        with tempfile.TemporaryDirectory() as directory:
            options = SimpleNamespace(project_report=value, output=pathlib.Path(directory)/'Bindings.cpp')
            pv.emit(options)
            text = options.output.read_text()
        self.assertRegex(text, r'#if WITH_EDITOR\n.*AutoBindPlainUsageReady.*\n.*ExistingClass\("FShared"\).Property')
        self.assertIn('offsetof(FShared, EditorValue)', text)

    def test_plain_declarations_are_batched_with_one_identity_owner(self):
        value = report(*[record('FPlain' + str(i)) for i in range(33)])
        pv.prepare(value)
        with tempfile.TemporaryDirectory() as directory:
            options = SimpleNamespace(project_report=value, output=pathlib.Path(directory)/'Bindings.cpp')
            pv.emit(options)
            shards = list(pathlib.Path(directory).glob('*-shard-*.cpp'))
            self.assertEqual(len(shards), 2)
            self.assertEqual(len(options.project_emitted_identities), 33)
            self.assertTrue(all(len(p.read_text().splitlines()) < 5000 for p in shards))

    def test_fixture_descriptor_is_a_template_until_project_staging(self):
        fixture = pathlib.Path(__file__).parent / 'Fixtures/PlainValues'
        self.assertFalse(list(fixture.rglob('*.uplugin')))
        self.assertEqual(len(list(fixture.rglob('*.uplugin.in'))), 1)
        project = pathlib.Path(__file__).parent / 'AutoBindBuildTool.csproj'
        self.assertIn('Fixtures/**', project.read_text())

    def test_dependency_call_reuses_selected_provider_and_emits_after_legacy(self):
        provider = record('FPayload', declaringModule='Payloads',
            headerPath='Source/Payloads/Public/Payload.h')
        owner = record('FOwner')
        value = {'canonicalName': 'FPayload', 'sourceSpelling': 'FPayload'}
        common = dict(inline=False, exported=True, disposition='curated',
                      reason='dependency-type-registration-required')
        query = member('FOwner', 'ReadPayload', returnType=value, **common)
        consume = member('Library', 'Read', kind='function', declaration_kind='FunctionDecl',
                         parameters=[{'type': value}], **common)
        document = report(provider, owner, query, consume)
        document['enabledBindingModules'] = ['Payloads', 'PlainFixture']
        for symbol in (provider, owner):
            symbol['disposition'] = 'curated'
        self.assertEqual({mc.identity(s) for s, *_ in pv.dependency_calls(document)},
                         {mc.identity(query), mc.identity(consume)})
        candidates = list(pv.dependency_calls(document))
        # Exercise the free function and the across-module receiver/return path.
        self.assertEqual(pv.prepare_dependency_calls(document, candidates, lambda s, t: True), [])
        self.assertEqual(query['plainDependencies']['FOwner']['roles'], ['owner'])
        self.assertEqual(query['plainDependencies']['FPayload']['roles'], ['return'])
        self.assertEqual(consume['plainDependencies']['FPayload']['roles'], ['parameter'])
        document['generatedPlainTypeNames'] = ['FOwner', 'FPayload']
        with tempfile.TemporaryDirectory() as directory:
            out = pathlib.Path(directory)
            options = SimpleNamespace(project_report=document, output=out/'Direct.cpp')
            self.assertFalse(gt.emit_direct(options))
            self.assertEqual(set(options.project_registration_expectations), {mc.identity(query), mc.identity(consume)})
            text = (out/'Direct-dependency-000.cpp').read_text()
            plain = SimpleNamespace(project_report=document, output=out/'Plain.cpp')
            self.assertFalse(pv.emit(plain))
            self.assertIn('"FPayload", TEXT("FPayload"), true);', plain.output.read_text())
            self.assertIn('EOrder::Late + 20002', text)
            self.assertIn('#include "Payload.h"', text)
            self.assertIn('Usage.GetAngelscriptTypeName() != FString(ANSI_TO_TCHAR(Name))', text)
            self.assertIn('GetModuleMode(FName(TEXT("Payloads")))', text)
            self.assertIn('AutoBindPlainDependencyReady<FPayload>(Engine, "FPayload", true)', text)
            self.assertIn('plain-dependency-provider-unavailable', text)
            self.assertIn('&& FAngelscriptTypeUsage', pv.dependency_check_source(dict(query,
                plainDependencyReflectedOwner='Public/Owner.h', ownerReflectionKind='USTRUCT')))
            self.assertNotIn('|| FunctionId == asALREADY_REGISTERED', text)
            self.assertIn('} }();', text)  # Skip returns from a single callable, not the callback.

    def test_dependency_call_rejects_unproved_provider_and_narrows_targets(self):
        for update, reason in (
                ({'headerPath': 'Source/Payloads/Internal/Payload.h'}, 'plain-dependency-definition-unavailable'),
                ({'declaringModule': 'Off'}, 'plain-dependency-provider-not-selected'),
                ({'plainCompilerProof': None}, 'plain-dependency-definition-unavailable'),
                ({'targetAvailability': ['Game']}, 'plain-dependency-target-unavailable'),
                ({'targetAvailability': ['Editor']}, None)):
            with self.subTest(update=update):
                provider = record('FPayload', **update)
                call = member('Scope','Read', kind='function', declaration_kind='FunctionDecl',
                    disposition='curated', reason='dependency-type-registration-required', inline=False, exported=True,
                    returnType={'canonicalName':'FPayload'})
                document = report(provider, call)
                document['enabledBindingModules'] = ['PlainFixture']
                failures = pv.prepare_dependency_calls(document, list(pv.dependency_calls(document)), lambda s, t: True)
                if reason:
                    self.assertEqual([failure['reason'] for failure in failures], [reason])
                    self.assertNotIn('plainDependencies', call)
                else:
                    self.assertEqual(failures, [])
                    self.assertEqual(call['targetAvailability'], ['Editor'])
                call['returnType'] = {'canonicalName':'FPayload **', 'pointer':True}
                self.assertFalse(list(pv.dependency_calls(document)))

    def test_method_uses_existing_direct_route(self):
        method = member('FPod', 'Read')
        value = report(record('FPod'), method)
        pv.prepare(value)
        self.assertIn('FPod', mc.registered_runtime_types(value))
        self.assertEqual(method['reason'], 'generated-plain-native-method')
        self.assertEqual(method['disposition'], 'direct')

    def test_plain_methods_retain_existing_reference_and_qualifier_policy(self):
        borrowed = member('FPod', 'Borrow', parameters=[{'type': {
            'canonicalName': 'int &', 'sourceSpelling': 'int &', 'reference': True}}])
        qualified = member('FPod', 'OnlyLValue', refQualifier=1)
        rvalue = member('FPod', 'Consume', parameters=[{'type': {
            'canonicalName': 'FPod &&', 'sourceSpelling': 'FPod &&', 'reference': True}}])
        value = report(record('FPod'), borrowed, qualified, rvalue)
        pv.prepare(value)
        self.assertTrue(all(s.get('reason') != 'generated-plain-native-method' for s in [borrowed, qualified, rvalue]))

    def test_plain_method_admits_const_value_reference(self):
        queried = member('FPod', 'Query', parameters=[{'name': 'Value', 'type': {
            'canonicalName': 'const int &', 'sourceSpelling': 'const int &', 'reference': True}}])
        rec = record('FPod')
        rec['disposition'] = 'curated'
        value = report(rec, queried)
        pv.prepare(value)
        self.assertEqual(queried['reason'], 'generated-plain-native-method')
        self.assertEqual(queried['disposition'], 'direct')
        self.assertEqual(queried['nativeSignature'],
                         {'backend': 'static', 'arguments': {'0': {'abi': 'in', 'native': 'int', 'storage': 'scalar'}}})
        import generate_tests as gt
        with tempfile.TemporaryDirectory() as directory:
            out_file = pathlib.Path(directory) / 'Bindings.cpp'
            gt.emit_direct(SimpleNamespace(
                project_report=value, output=out_file, module='Engine', target='Editor',
                external_link_rejections={}, unsafe_template_headers=set(),
                available_modules={'Engine'}, public_only=False, max_bindings=None))
            emitted = out_file.read_text(encoding='utf-8')
        self.assertIn('int Query(const int&in Value)', emitted)
        self.assertIn('using FAutoBindMethodPointer = int (FPod::*)(const int&);', emitted)

    def test_plain_method_rejects_non_value_or_writable_references(self):
        unknown = member('FPod', 'Query', parameters=[{'type': {
            'canonicalName': 'const FUnknown &', 'sourceSpelling': 'const FUnknown &', 'reference': True}}])
        mutable = member('FPod', 'Borrow', parameters=[{'type': {
            'canonicalName': 'int &', 'sourceSpelling': 'int &', 'reference': True}}])
        output = member('FPod', 'Fetch', parameters=[{'name': 'Out', 'type': {
            'canonicalName': 'int &', 'sourceSpelling': 'int &', 'reference': True}}])
        value = report(record('FPod'), unknown, mutable, output)
        pv.prepare(value)
        for symbol in (unknown, mutable, output):
            self.assertNotEqual(symbol.get('reason'), 'generated-plain-native-method')

    def test_emission_constructs_copies_fields_and_overloads(self):
        owner = record('FTracked')
        field = member('FTracked', 'Value', 'FieldDecl', kind='data-member')
        bits = member('FTracked', 'Bits', 'FieldDecl', kind='data-member', bitField=True)
        ctor = member('FTracked', 'FTracked', 'Constructor', parameters=[{'type': {'canonicalName': 'int', 'sourceSpelling': 'int'}}])
        value = report(owner, field, bits, ctor, member('FTracked', 'FTracked', 'Constructor'), member('FTracked', '~FTracked', 'Destructor'))
        pv.prepare(value)
        with tempfile.TemporaryDirectory() as directory:
            options = SimpleNamespace(project_report=value, output=pathlib.Path(directory)/'Bindings.cpp')
            skipped = pv.emit(options)
            text = options.output.read_text()
        self.assertIn('AutoBindDeclarePlain<FTracked, true, true, true>', text)
        self.assertIn('offsetof(FTracked, Value)', text)
        self.assertNotIn('offsetof(FTracked, Bits)', text)
        self.assertEqual(skipped[0]['reason'], 'plain-field-not-addressable')
        self.assertIn('AutoBindPlainConstructor<FTracked, int>', text)
        self.assertIn('if constexpr (Copy && std::is_copy_constructible_v<T>)', text)
        self.assertIn('AutoBindPlainOwners.Contains(Type)', text)
        self.assertIn('Early + 2', text)
        self.assertIn('Early + 3', text)


class ProjectPluginCollectionTests(unittest.TestCase):
    def test_project_inventory_and_mixed_include_closure(self):
        with tempfile.TemporaryDirectory() as directory:
            base = pathlib.Path(directory)
            project, engine = base / 'Project', base / 'EngineRoot'
            def put(root, name, text):
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(text)
                return path
            put(engine, 'Engine/Build/Build.version', json.dumps(dict(MajorVersion=5, MinorVersion=8, PatchVersion=3)))
            put(engine, 'Engine/Source/Runtime/Core/Core.Build.cs', '// core rule')
            put(engine, 'Engine/Source/Runtime/Core/Public/CoreMinimal.h', '// engine declaration')
            descriptor = put(project, 'Plugins/Plain/Plain.uplugin', json.dumps(dict(Modules=[dict(Name='Plain', Type='Runtime')])))
            put(project, 'Plugins/Plain/Source/Plain/Plain.Build.cs', '// project rule')
            header = put(project, 'Plugins/Plain/Source/Plain/Public/Plain.h', '#include "CoreMinimal.h"\nstruct FPlain { int Value; };')
            contract = dict(targetPolicy='RuntimeAndEditor', modules=[dict(name='Plain', plugin='Plain', type='Runtime')])
            inventory = host.refresh_inventory(project, engine, contract,
                [dict(root='project', path=descriptor.relative_to(project).as_posix(), plugin='Plain')], {})
            row = inventory['modules']['Plain']
            self.assertEqual(row['root'], 'project')
            self.assertEqual(row['headers'], [header.relative_to(project).as_posix()])
            put(project, 'Config/DefaultAngelscriptAutoBind.ini', '[AngelscriptAutoBind]\nbEnableAutoBind=True\n'
                '[AngelscriptAutoBind.Project]\nSchemaVersion=1\nPlugins=Plain\nTargetPolicy=RuntimeAndEditor\n'
                '[AngelscriptAutoBind.Plain]\nbEnabled=True\nMode=Direct\n')
            put(project, 'Demo.uproject', json.dumps(dict(FileVersion=3, Plugins=[dict(Name='Plain', Enabled=True)])))
            inventory_path = put(base, 'inventory.json', json.dumps(inventory))
            consumer = base / 'Consumer'
            mc.prepare(SimpleNamespace(engine_root=engine, project_root=consumer, selection_project=project,
                inventory=inventory_path, output=base/'prepared.json', modules=['Plain'], plugin=None))
            definition = json.loads((consumer/'AutoBindCoverage.uproject').read_text())
            self.assertNotIn('AdditionalPluginDirectories', definition)
            self.assertEqual((consumer/'Plugins').resolve(), (project/'Plugins').resolve())
            self.assertTrue(header.is_file())
            self.assertIsNone(mc.standalone_header_exclusion(engine, row['headers'][0], project))
            put(base, 'commands.json', '[]')
            for target in ('AutoBindCoverageEditor', 'AutoBindCoverage'):
                def launch(command, **kwargs):
                    self.assertEqual(pathlib.Path(command[command.index('--header') + 1]), header)
                    self.assertEqual(pathlib.Path(command[command.index('--project-root') + 1]), project)
                    mc.write(pathlib.Path(command[command.index('--output') + 1]), {'contract': {}, 'symbols': []})
                    return subprocess.CompletedProcess(command, 0, '', '')
                options = SimpleNamespace(engine_root=engine, project_root=project, inventory=inventory_path,
                    modules=['Plain'], plugin=None, target=target, output_dir=base/target,
                    compile_commands=base/'commands.json', engine_profile='fixture', tool_version='fixture',
                    helper=base/'helper', jobs=1, header_timeout=10, candidate_report=None)
                with mock.patch.object(mc, 'command_for', return_value=str(consumer/'Source/CoveragePlain/CoveragePlain.cpp')), \
                     mock.patch.object(mc.launcher.CollectionSession, 'run', side_effect=launch):
                    self.assertEqual(mc.collect(options), 0)
                self.assertTrue(mc.read(options.output_dir/'module-ir.json')['complete'])
            self.assertIn('Plain', (consumer/'Source/CoveragePlain/CoveragePlain.Build.cs').read_text())
            allow = put(project, 'Plugins/Plain/Source/Plain/Public/AllowFlags.h', '// HEADER_UNIT_SKIP - Not included directly')
            hide = put(project, 'Plugins/Plain/Source/Plain/Public/HideFlags.h', '// paired header')
            exclusion = mc.standalone_header_exclusion(engine, allow.relative_to(project).as_posix(), project)
            self.assertEqual(exclusion['pairedHeader'], hide.relative_to(project).as_posix())
            relative_header = header.relative_to(project).as_posix()
            contract = dict(target='AutoBindCoverageEditor', engineProfile='fixture', headerPath=relative_header,
                            inputDigest=mc.launcher.digest_file(header))
            put(base, 'counterpart.json', json.dumps(dict(contract=contract, symbols=[dict(
                declarationKind='StructDecl', canonicalName='FPlain', headerPath=relative_header)])))
            counterpart = dict(complete=True, target='AutoBindCoverageEditor', engineProfile='fixture', headers=[dict(
                module='Plain', header=relative_header, status='collected', contract=contract, output='counterpart.json')])
            failed = dict(module='Plain', header=relative_header, status='skipped', hardFailure=False,
                          recordedHeaderFailure=True, skipReasonCode='header-parse-error')
            self.assertIsNotNone(mc.soft_failure_without_enums(engine, failed, counterpart, base, 'fixture', project))
            closure = mc.dependency_include_closure(engine, inventory, ['Plain'], project)
            self.assertEqual([m['module'] for m in closure['modules']], ['Core'])
            owners = ps.HeaderOwners(project, engine, mc.read)
            self.assertEqual(owners.owner(row['headers'][0])['root'], 'project')
            self.assertEqual(owners.owner('Engine/Source/Runtime/Core/Public/CoreMinimal.h')['root'], 'engine')
            changed = header.with_suffix('.other')
            self.assertEqual(ps.source_path(engine, project, changed.relative_to(project).as_posix()), changed)
            with self.assertRaises(ValueError):
                ps.source_path(engine, project, '../outside.h')

    def test_project_module_export_paths_share_existing_export_proof(self):
        with tempfile.TemporaryDirectory() as directory:
            base = pathlib.Path(directory)
            engine, project = base / 'Engine', base / 'Project'
            row = dict(root='project', directory='Plugins/Plain/Source/Plain', plugin='Plain')
            binary, library = exports.module_binaries(engine, 'Plain', row, project)
            self.assertTrue(binary.is_relative_to(project / 'Plugins/Plain'))
            self.assertTrue(library.is_relative_to(project / 'Plugins/Plain'))
            snapshot = exports.cached_export_snapshot(engine, 'Plain', row, base / 'Cache', project)
            self.assertEqual(snapshot['root'], 'project')
            self.assertEqual(snapshot['reason'], 'module-link-input-unavailable')
            self.assertNotIn(str(project), snapshot['binary'])

    def test_native_path_cache_preserves_both_roots_and_excludes_external_paths(self):
        compiler = shutil.which('c++')
        if not compiler:
            self.skipTest('C++ compiler unavailable')
        source = (host.TOOL_ROOT / 'Tools/HeaderCollector/main.cpp').read_text()
        cache = source.split('class PortablePathCache', 1)[1].split('bool GetOption(', 1)[0]
        begin, end = cache.index('\tstd::string ForFile('), cache.index('\nprivate:')
        cache = cache[:begin] + cache[end:]
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            engine, project = root / 'EngineRoot', root / 'Project'
            engine.mkdir(); project.mkdir()
            body = '#include <filesystem>\n#include <string>\n#include <vector>\n#include <unordered_map>\nusing CXFile = void*;\nclass PortablePathCache' + cache
            body += '\nint main() { PortablePathCache Cache(' + json.dumps(str(engine)) + ', ' + json.dumps(str(project)) + ');\n'
            for path, expected in [(engine/'Engine/Core.h', 'Engine/Core.h'), (project/'Plugins/Plain.h', 'Plugins/Plain.h'),
                                   (project/'Intermediate/Generated.h', 'Intermediate/Generated.h'), (root/'Outside.h', '')]:
                body += 'if (Cache.ForPath(' + json.dumps(str(path)) + ') != ' + json.dumps(expected) + ') return 1;\n'
            body += 'return 0; }\n'
            unit, program = root/'cache.cpp', root/'cache'
            unit.write_text(body)
            subprocess.run([compiler, '-std=c++17', str(unit), '-o', str(program)], check=True, capture_output=True, text=True)
            subprocess.run([str(program)], check=True, timeout=10)


    def test_plain_const_ref_param_uses_registered_value_storage_not_ustruct(self):
        import dual_backend
        method = member('FPlainSample', 'SetData', returnType={'canonicalName': 'void', 'sourceSpelling': 'void'},
                        parameters=[{'name': 'RHS', 'type': {'canonicalName': 'const FPlainSample &', 'sourceSpelling': 'const FPlainSample &', 'reference': True, 'constQualified': True}}])
        value = report(record('FPlainSample'), method)
        pv.prepare(value)
        self.assertEqual(method['disposition'], 'direct')
        self.assertEqual(method['nativeSignature']['arguments']['0']['storage'], 'registered-value')
        # Also verify dual_backend wraps !WITH_EDITOR-only shards cleanly
        game_only = {'id': 'M|FVal::Eq|bool(const FVal &) const', 'declaringModule': 'M', 'owner': 'FVal',
                     'canonicalName': 'FVal::Eq', 'overloadKey': 'FVal::Eq|bool(const FVal &) const',
                     'disposition': 'direct', 'reason': dual_backend.RULE, 'targetAvailability': ['Game'],
                     'returnType': {'canonicalName': 'bool', 'sourceSpelling': 'bool'},
                     'parameters': [{'name': 'Input', 'type': {'canonicalName': 'const FVal &', 'sourceSpelling': 'const FVal &'}}]}
        rendered = dual_backend.render([game_only], None, lambda s: '!WITH_EDITOR', 'M_Runtime')
        self.assertEqual(rendered[0], '#if !WITH_EDITOR')
        self.assertEqual(rendered[-1], '#endif')


if __name__ == '__main__':
    unittest.main()
