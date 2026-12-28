// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
using System;
using System.IO;
using System.Text;
using UnrealBuildTool;

namespace UnrealBuildTool.Rules
{
	public class AngelscriptManualBindCoreFoundation : ModuleRules
	{
        private static readonly string[] SdkFiles = {
            "include/angelscript.h", "source/as_objecttype.h", "source/as_objecttype.cpp",
            "source/as_context.h", "source/as_context.cpp"
        };

        // Hashes exclude hook-marker and blank lines so source and release exports agree.
        // Each row is a complete SDK profile; files from different profiles
        // must never be combined. Layout assertions remain in FoundationSDK.h.
        private static readonly string[][] SdkDigests = {
            new[] {
                "d3c5c8584a2e3bf550f45d70239e0905fbacbec35c947e4bc27457fc6c186adf",
                "0d74cff40280e493c4a62d9a82c7e726664b11ca17932c08ebec82d3a0d6fb0b",
                "7014020bf4283c29078f35b10ed35942e28d52cd67c41d82f18e64e4ccf73ba7",
                "efbd0e035f32e4e145e15129b34602dbfe5d453bc153f939ac71bb400f852157",
                "360ec6e5ec009675ae561656eb28cc3df280f16858512e439657b8b16a10400f"
            },
            // Runtime 2f3afb8: class-based reference dispatch and VM struct identity
            // retirement; execution scopes and object type layout unchanged.
            new[] {
                "662181f4ca7396fc4938b11722af3ff4ee8b8a0b94bc08cce22f187155d12cf0",
                "0d74cff40280e493c4a62d9a82c7e726664b11ca17932c08ebec82d3a0d6fb0b",
                "609d1bba73101705a63c8f228bc02ab75438b7c12560bc83c7d2ee4e346a9b23",
                "017e0172eed7355760d7d9434a25a9555cdda13fab4ea71228fe171cf39068b7",
                "63ddbff7b04419b1ec744160f4078a84cad3c028bfaca0ceeabae6eb08163e35"
            },
            // Runtime 5b100d8 only wraps an existing third-party hook call in
            // as_context.cpp; its SDK profile and quiescence behavior are unchanged.
            new[] {
                "662181f4ca7396fc4938b11722af3ff4ee8b8a0b94bc08cce22f187155d12cf0",
                "0d74cff40280e493c4a62d9a82c7e726664b11ca17932c08ebec82d3a0d6fb0b",
                "609d1bba73101705a63c8f228bc02ab75438b7c12560bc83c7d2ee4e346a9b23",
                "017e0172eed7355760d7d9434a25a9555cdda13fab4ea71228fe171cf39068b7",
                "048e7e75a5aeca47f88aeb5ea00e888b33ed050ab3773bfbb67a95711791b5a1"
            },
            // Runtime bbf7a901 adds a stack-local interpreter execution reader;
            // SDK type layouts, exported signatures and inline interfaces are unchanged.
            new[] {
                "662181f4ca7396fc4938b11722af3ff4ee8b8a0b94bc08cce22f187155d12cf0",
                "0d74cff40280e493c4a62d9a82c7e726664b11ca17932c08ebec82d3a0d6fb0b",
                "609d1bba73101705a63c8f228bc02ab75438b7c12560bc83c7d2ee4e346a9b23",
                "017e0172eed7355760d7d9434a25a9555cdda13fab4ea71228fe171cf39068b7",
                "bb8d527575dea3cf6230e1cd501fd2cb0eb842b55cbb4223ab66d10bbedeb44d"
            },
            // UE-AS fork d811c292 adds debugger scope checks in as_context.cpp;
            // SDK layouts, exported signatures and quiescence behavior are unchanged.
            new[] {
                "662181f4ca7396fc4938b11722af3ff4ee8b8a0b94bc08cce22f187155d12cf0",
                "0d74cff40280e493c4a62d9a82c7e726664b11ca17932c08ebec82d3a0d6fb0b",
                "609d1bba73101705a63c8f228bc02ab75438b7c12560bc83c7d2ee4e346a9b23",
                "017e0172eed7355760d7d9434a25a9555cdda13fab4ea71228fe171cf39068b7",
                "9801d4d7fec28292e6d70cfce369caf7fe8c937743d80a398d149e55cbe6a076"
            },
            // Editor struct layout invalidation; SDK type layouts are unchanged.
            new[] {
                "662181f4ca7396fc4938b11722af3ff4ee8b8a0b94bc08cce22f187155d12cf0",
                "0d74cff40280e493c4a62d9a82c7e726664b11ca17932c08ebec82d3a0d6fb0b",
                "609d1bba73101705a63c8f228bc02ab75438b7c12560bc83c7d2ee4e346a9b23",
                "017e0172eed7355760d7d9434a25a9555cdda13fab4ea71228fe171cf39068b7",
                "ca45f5e558ace061b7561cf945a3b9fa8df470a38dc38401706d4c997f4df02d"
            },
            // Core 0.1.3 removes extension-only struct binding and interface hooks;
            // SDK layouts and the execution quiescence contract are unchanged.
            new[] {
                "662181f4ca7396fc4938b11722af3ff4ee8b8a0b94bc08cce22f187155d12cf0",
                "0d74cff40280e493c4a62d9a82c7e726664b11ca17932c08ebec82d3a0d6fb0b",
                "7014020bf4283c29078f35b10ed35942e28d52cd67c41d82f18e64e4ccf73ba7",
                "7946e0a8765e0d45ac55f3a691a303e9334a25f7b1b59bcf1ca285b203824b34",
                "9801d4d7fec28292e6d70cfce369caf7fe8c937743d80a398d149e55cbe6a076"
            },
            // Core 0.2 adds struct lifetime observation without changing SDK layouts.
            new[] {
                "662181f4ca7396fc4938b11722af3ff4ee8b8a0b94bc08cce22f187155d12cf0",
                "0d74cff40280e493c4a62d9a82c7e726664b11ca17932c08ebec82d3a0d6fb0b",
                "ca8cf9a6255c189e431e8d51847180d4e752cde75e93c41f476a07386f5145cd",
                "7946e0a8765e0d45ac55f3a691a303e9334a25f7b1b59bcf1ca285b203824b34",
                "adc1fcf3dea61b754c78fcf90ea2f58f18617a11a1fcbc7616f7adab4adf8df4"
            },
            // Core 0.2: struct lifetime observation and execution-budget context;
            // Foundation's accessed SDK fields and public base interfaces are unchanged.
            new[] {
                "662181f4ca7396fc4938b11722af3ff4ee8b8a0b94bc08cce22f187155d12cf0",
                "0d74cff40280e493c4a62d9a82c7e726664b11ca17932c08ebec82d3a0d6fb0b",
                "ca8cf9a6255c189e431e8d51847180d4e752cde75e93c41f476a07386f5145cd",
                "d71fe4b3a90367fa0db41d709a93df7900c7dbe28c85ff5b87b3b4abd3f5c599",
                "22c0309495d7b4fdbe8be677a6cedb2c0ac675bee1cc44bd42ca10d8a8250100"
            },
            // Runtime a6d117e6: budget cleanup hooks retain native value destruction
            // through the shared exception-unwind path.
            new[] {
                "662181f4ca7396fc4938b11722af3ff4ee8b8a0b94bc08cce22f187155d12cf0",
                "0d74cff40280e493c4a62d9a82c7e726664b11ca17932c08ebec82d3a0d6fb0b",
                "ca8cf9a6255c189e431e8d51847180d4e752cde75e93c41f476a07386f5145cd",
                "d71fe4b3a90367fa0db41d709a93df7900c7dbe28c85ff5b87b3b4abd3f5c599",
                "88588a8100728d57933cde7bb1f9f9446dd8ede68509e43960bd9e7015790aa6"
            },
            // VM dispatch rejects objects of removed script classes; SDK layouts
            // and the Foundation execution-scope contract are unchanged.
            new[] {
                "662181f4ca7396fc4938b11722af3ff4ee8b8a0b94bc08cce22f187155d12cf0",
                "0d74cff40280e493c4a62d9a82c7e726664b11ca17932c08ebec82d3a0d6fb0b",
                "ca8cf9a6255c189e431e8d51847180d4e752cde75e93c41f476a07386f5145cd",
                "d71fe4b3a90367fa0db41d709a93df7900c7dbe28c85ff5b87b3b4abd3f5c599",
                "8b002ade217518e27c3493c3ca2def80434cb5a8ea55758489abe85f57118d90"
            },
            // Runtime 7f280e4: editor-only registration-origin cleanup on
            // object type invalidation; SDK layouts and execution scopes are unchanged.
            new[] {
                "662181f4ca7396fc4938b11722af3ff4ee8b8a0b94bc08cce22f187155d12cf0",
                "0d74cff40280e493c4a62d9a82c7e726664b11ca17932c08ebec82d3a0d6fb0b",
                "54aafd07fffaf9dc04074e0e26004d7d88c37616b1ec5218cd0aaecc46cf7c58",
                "d71fe4b3a90367fa0db41d709a93df7900c7dbe28c85ff5b87b3b4abd3f5c599",
                "8b002ade217518e27c3493c3ca2def80434cb5a8ea55758489abe85f57118d90"
            },
            // Core 0.1.3 release Runtime 3c220313: no 0.2 struct lifetime or
            // execution-budget extensions; Foundation execution quiescence remains.
            new[] {
                "662181f4ca7396fc4938b11722af3ff4ee8b8a0b94bc08cce22f187155d12cf0",
                "0d74cff40280e493c4a62d9a82c7e726664b11ca17932c08ebec82d3a0d6fb0b",
                "7014020bf4283c29078f35b10ed35942e28d52cd67c41d82f18e64e4ccf73ba7",
                "7946e0a8765e0d45ac55f3a691a303e9334a25f7b1b59bcf1ca285b203824b34",
                "f4518406f1c924d6235e12960d1ce0f33ae3d100354cad540aae810748beb32d"
            },
            // Runtime d806f064 (UE-AS fork f62dffb7): asEFuncType int8 underlying type,
            // legacy module import removal, and as_context cleanup; SDK layouts and
            // execution scopes are unchanged.
            new[] {
                "6f7df8161ec60b85027e7320cc80db98ada1350e12b539f0eb2c613fef46fa2c",
                "0d74cff40280e493c4a62d9a82c7e726664b11ca17932c08ebec82d3a0d6fb0b",
                "ad62c107ba1ccce985320441ee81fb718a5982567fae41d5eaef73b18ab3bb92",
                "d71fe4b3a90367fa0db41d709a93df7900c7dbe28c85ff5b87b3b4abd3f5c599",
                "ec02dd91ca715e53b7d112bac8fa78401f8b4a1a80c80966a626d04135de45dc"
            },
            // Runtime d11fd6b0 (UE 5.9 bring-up): asFunctionPtr<asGENFUNC_t> 64-bit
            // pointer cast adjustment; SDK layouts and execution scopes are unchanged.
            new[] {
                "a4887ec1b897d445d7a38a5c06afedc1d42c9dd338ff304925dbd5ca3532c41d",
                "0d74cff40280e493c4a62d9a82c7e726664b11ca17932c08ebec82d3a0d6fb0b",
                "ad62c107ba1ccce985320441ee81fb718a5982567fae41d5eaef73b18ab3bb92",
                "d71fe4b3a90367fa0db41d709a93df7900c7dbe28c85ff5b87b3b4abd3f5c599",
                "ec02dd91ca715e53b7d112bac8fa78401f8b4a1a80c80966a626d04135de45dc"
            }
        };

        private void RequireSdkProfile()
        {
            // Resolve the module actually selected by UBT, including a project
            // plugin overriding the engine plugin of the same name.
            string RuntimeRoot = Directory.GetParent(GetModuleDirectory("AngelscriptCode")).Parent.FullName;
            string[] Actual = new string[SdkFiles.Length];
            for (int Index = 0; Index < SdkFiles.Length; ++Index)
            {
                string FullPath = Path.Combine(RuntimeRoot, "ThirdParty", SdkFiles[Index]);
                if (!File.Exists(FullPath))
                    throw new BuildException("ANGELSCRIPT_AUTOBIND_FOUNDATION_SDK_FILE_MISSING: " + SdkFiles[Index]);
                ExternalDependencies.Add(FullPath);
                Actual[Index] = ComputeNormalizedSdkSha256(FullPath);
            }
            for (int Profile = 0; Profile < SdkDigests.Length; ++Profile)
            {
                bool Matches = true;
                for (int Index = 0; Index < Actual.Length; ++Index)
                    Matches &= String.Equals(Actual[Index], SdkDigests[Profile][Index], StringComparison.Ordinal);
                if (Matches)
                {
                    PrivateDefinitions.Add("ANGELSCRIPT_AUTOBIND_RUNTIME_QUIESCENCE=" + (Profile == 0 ? "0" : "1"));
                    return;
                }
            }
            throw new BuildException("ANGELSCRIPT_AUTOBIND_FOUNDATION_SDK_DIGEST_MISMATCH: " + String.Join(",", Actual));
        }

		private static string ComputeNormalizedSdkSha256(string FullPath)
		{
            var Normalized = new StringBuilder();
            foreach (string Line in File.ReadLines(FullPath, Encoding.UTF8))
            {
                string Marker = Line.Trim();
                bool IsHookMarker = (Marker.StartsWith("// === BEGIN CUVISS STUDIO HOOK:", StringComparison.Ordinal)
                    || Marker.StartsWith("// === END CUVISS STUDIO HOOK:", StringComparison.Ordinal))
                    && Marker.EndsWith("===", StringComparison.Ordinal);
                if (!String.IsNullOrWhiteSpace(Line) && !IsHookMarker)
                    Normalized.Append(Line).Append('\n');
            }
            // UE 5.4 rules compilation omits the HashAlgorithm reference assembly.
            Type Sha256 = System.Type.GetType("System.Security.Cryptography.SHA256, System.Security.Cryptography.Algorithms", true);
            byte[] Digest = (byte[])Sha256.GetMethod("HashData", new[] { typeof(byte[]) })
                .Invoke(null, new object[] { Encoding.UTF8.GetBytes(Normalized.ToString()) });
            return BitConverter.ToString(Digest).Replace("-", "").ToLowerInvariant();
		}

		public AngelscriptManualBindCoreFoundation(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
			bUsePrecompiled = UnrealBuildTool.Rules.SoloASBridgeBuildPath.ShouldUsePrecompiled(this, Target, bUsePrecompiled);

			RequireSdkProfile();

			PublicIncludePaths.Add(ModuleDirectory + "/Public");
			PublicIncludePaths.Add(ModuleDirectory + "/Public/Any");
			PublicIncludePaths.Add(ModuleDirectory + "/Public/Delegates");
			PublicIncludePaths.Add(ModuleDirectory + "/Public/Pointers");
			PublicIncludePaths.Add(ModuleDirectory + "/Public/Shared");
			PublicIncludePaths.Add(ModuleDirectory + "/Public/Shared/Templates");
			PrivateIncludePaths.Add(ModuleDirectory + "/Private");
			PrivateIncludePaths.Add(ModuleDirectory + "/Private/Any");
			PrivateIncludePaths.Add(ModuleDirectory + "/Private/Core");
			PrivateIncludePaths.Add(ModuleDirectory + "/Private/Delegates");
			PrivateIncludePaths.Add(ModuleDirectory + "/Private/Pointers");
			PrivateIncludePaths.Add(ModuleDirectory + "/Private/Shared");
			PrivateIncludePaths.Add(ModuleDirectory + "/Private/Shared/Tests/Fixtures");

			PublicDependencyModuleNames.AddRange(new string[]
			{
				"Core",
				"CoreUObject",
				"AngelscriptCode",
                "StructUtils"
			});

			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"Engine",
				"SoloASBridge"
			});
			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.Add("UnrealEd");
			}
		}
	}
}
