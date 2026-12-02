// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

namespace AngelscriptAutoBind::Mcp
{
	/**
	 * Handles one MCP JSON-RPC request against the current immutable catalog.
	 * A valid notification returns true with an empty response; malformed input
	 * returns a JSON-RPC error response when the request contains an id.
	 */
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API bool HandleMcpJsonRpcRequest(
		const FString& RequestJson,
		FString& OutResponseJson);
}
