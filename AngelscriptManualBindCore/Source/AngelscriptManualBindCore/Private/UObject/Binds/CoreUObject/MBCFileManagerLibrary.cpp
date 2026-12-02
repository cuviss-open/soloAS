// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
// The implementation is retained as an IFileManager/IPlatformFile wrapper;
// the local directory visitors are implementation details.

#include "UObject/MBCFileManagerLibrary.h"

#include "HAL/FileManager.h"

void UMBCFileManagerLibrary::FindFiles(const FString& Directory, const FString& Extension, TArray<FString>& OutFiles)
{
	IFileManager::Get().FindFiles(OutFiles, *Directory, *Extension);
}

void UMBCFileManagerLibrary::FindFilesRecursive(const FString& StartDirectory, const FString& Pattern, TArray<FString>& OutFiles)
{
	IFileManager::Get().FindFilesRecursive(OutFiles, *StartDirectory, *Pattern, true, false);
}

bool UMBCFileManagerLibrary::FileExists(const FString& FilePath)
{
	return IFileManager::Get().FileExists(*FilePath);
}

bool UMBCFileManagerLibrary::DirectoryExists(const FString& Directory)
{
	return IFileManager::Get().DirectoryExists(*Directory);
}

bool UMBCFileManagerLibrary::MakeDirectory(const FString& Directory, bool bTree)
{
	return IFileManager::Get().MakeDirectory(*Directory, bTree);
}

bool UMBCFileManagerLibrary::DeleteFile(const FString& FilePath, bool RequireExists, bool EvenReadOnly, bool Quiet)
{
	return IFileManager::Get().Delete(*FilePath, RequireExists, EvenReadOnly, Quiet);
}

bool UMBCFileManagerLibrary::DeleteDirectory(const FString& Directory, bool RequireExists, bool Tree)
{
	return IFileManager::Get().DeleteDirectory(*Directory, RequireExists, Tree);
}

bool UMBCFileManagerLibrary::CopyFile(const FString& Dest, const FString& Src, bool Replace, bool EvenIfReadOnly)
{
	return IFileManager::Get().Copy(*Dest, *Src, Replace, EvenIfReadOnly) == COPY_OK;
}

bool UMBCFileManagerLibrary::MoveFile(const FString& Dest, const FString& Src, bool Replace, bool EvenIfReadOnly)
{
	return IFileManager::Get().Move(*Dest, *Src, Replace, EvenIfReadOnly);
}

bool UMBCFileManagerLibrary::IsReadOnly(const FString& FilePath)
{
	return IFileManager::Get().IsReadOnly(*FilePath);
}

int64 UMBCFileManagerLibrary::GetFileSize(const FString& FilePath)
{
	return IFileManager::Get().FileSize(*FilePath);
}

FDateTime UMBCFileManagerLibrary::GetTimeStamp(const FString& FilePath)
{
	return IFileManager::Get().GetTimeStamp(*FilePath);
}

bool UMBCFileManagerLibrary::SetTimeStamp(const FString& FilePath, const FDateTime& NewTime)
{
	return IFileManager::Get().SetTimeStamp(*FilePath, NewTime);
}

FDateTime UMBCFileManagerLibrary::GetAccessTime(const FString& FilePath)
{
	return IFileManager::Get().GetAccessTimeStamp(*FilePath);
}

FString UMBCFileManagerLibrary::ConvertToRelativePath(const FString& FilePath)
{
	return IFileManager::Get().ConvertToRelativePath(*FilePath);
}

FString UMBCFileManagerLibrary::ConvertToAbsolutePathForRead(const FString& FilePath)
{
	return IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead(*FilePath);
}

FString UMBCFileManagerLibrary::ConvertToAbsolutePathForWrite(const FString& FilePath)
{
	return IFileManager::Get().ConvertToAbsolutePathForExternalAppForWrite(*FilePath);
}
