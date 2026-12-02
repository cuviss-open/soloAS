// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
// The declarations and IFileManager wrapper surface are retained; C++ defaults
// are represented by CPP_Default_ metadata for bound signatures.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "MBCFileManagerLibrary.generated.h"

/*
 * Function wrappers for IFileManager::Get().
 */
UCLASS()
class ANGELSCRIPTMANUALBINDCORE_API UMBCFileManagerLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// Find files without recursing into subdirectories.
	UFUNCTION(BlueprintCallable, Category = "FileManager")
	static void FindFiles(const FString& Directory, const FString& Extension, TArray<FString>& OutFiles);

	// Find files recursively.
	UFUNCTION(BlueprintCallable, Category = "FileManager")
	static void FindFilesRecursive(const FString& StartDirectory, const FString& Pattern, TArray<FString>& OutFiles);

	// Test whether a file exists.
	UFUNCTION(BlueprintPure, Category = "FileManager")
	static bool FileExists(const FString& FilePath);

	// Test whether a directory exists.
	UFUNCTION(BlueprintPure, Category = "FileManager")
	static bool DirectoryExists(const FString& Directory);

	// Create a directory.
	UFUNCTION(BlueprintCallable, Category = "FileManager", meta = (CPP_Default_bTree = "false"))
	static bool MakeDirectory(const FString& Directory, bool bTree);

	// Delete a file.
	UFUNCTION(BlueprintCallable, Category = "FileManager", meta = (CPP_Default_RequireExists = "false", CPP_Default_EvenReadOnly = "false", CPP_Default_Quiet = "false"))
	static bool DeleteFile(const FString& FilePath, bool RequireExists, bool EvenReadOnly, bool Quiet);

	// Delete a directory.
	UFUNCTION(BlueprintCallable, Category = "FileManager", meta = (CPP_Default_RequireExists = "false", CPP_Default_Tree = "false"))
	static bool DeleteDirectory(const FString& Directory, bool RequireExists, bool Tree);

	// Copy a file.
	UFUNCTION(BlueprintCallable, Category = "FileManager", meta = (CPP_Default_Replace = "true", CPP_Default_EvenIfReadOnly = "false"))
	static bool CopyFile(const FString& Dest, const FString& Src, bool Replace, bool EvenIfReadOnly);

	// Move a file.
	UFUNCTION(BlueprintCallable, Category = "FileManager", meta = (CPP_Default_Replace = "true", CPP_Default_EvenIfReadOnly = "false"))
	static bool MoveFile(const FString& Dest, const FString& Src, bool Replace, bool EvenIfReadOnly);

	// Test whether a file is read-only.
	UFUNCTION(BlueprintPure, Category = "FileManager")
	static bool IsReadOnly(const FString& FilePath);

	// Get a file's size.
	UFUNCTION(BlueprintPure, Category = "FileManager")
	static int64 GetFileSize(const FString& FilePath);

	// Get a file's modification timestamp.
	UFUNCTION(BlueprintPure, Category = "FileManager")
	static FDateTime GetTimeStamp(const FString& FilePath);

	// Set a file's modification timestamp.
	UFUNCTION(BlueprintCallable, Category = "FileManager")
	static bool SetTimeStamp(const FString& FilePath, const FDateTime& NewTime);

	// Get a file's access timestamp.
	UFUNCTION(BlueprintPure, Category = "FileManager")
	static FDateTime GetAccessTime(const FString& FilePath);

	// Convert a path to a relative path.
	UFUNCTION(BlueprintPure, Category = "FileManager")
	static FString ConvertToRelativePath(const FString& FilePath);

	// Convert a path to an absolute path for reading.
	UFUNCTION(BlueprintPure, Category = "FileManager")
	static FString ConvertToAbsolutePathForRead(const FString& FilePath);

	// Convert a path to an absolute path for writing.
	UFUNCTION(BlueprintPure, Category = "FileManager")
	static FString ConvertToAbsolutePathForWrite(const FString& FilePath);

};
