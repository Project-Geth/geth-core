// Copyright (c) 2026 Ætherknot. SPDX-License-Identifier: MIT
// UE 5.9 integration layer over the dependency-free MEA save codec.
//
// The codec itself (GethSaveFormat.h) is header-only, C++17 and has no engine
// dependencies, so the same translation unit builds under cl.exe and here.
// This layer adds UE-native file IO, error reporting and a round-trip API.

#pragma once

#include "CoreMinimal.h"

namespace geth
{

	/** Outcome of parsing and re-emitting one FBCHUNKS save. */
	struct FRoundTripReport
	{
		bool		bOk = false;
		FString		FilePath;
		FString		Error;

		int64		BodyBytes = 0;
		int64		EmitBytes = 0;
		int64		DiffCount = 0;

		int32		AgentCount = 0;
		int32		HeapCount = 0;
		int32		BundleCount = 0;

		bool		bMetaCrcOk = false;
		bool		bDataCrcOk = false;

		FString		ToString() const;
	};

	/**
	 * Parse and re-emit a single save file. Never throws; failures come back
	 * in Report.Error. bOk is true only when the re-emitted body is
	 * byte-identical to the parsed body and both CRCs verify.
	 */
	PROJECT_GETH_API FRoundTripReport RoundTripSaveFile(const FString& FilePath);

	/**
	 * Round-trip every file directly inside DirPath (non-recursive). Files
	 * that are not FBCHUNKS containers are skipped silently, matching the
	 * reference reader's behaviour on ProfOpts and GstAudio blobs.
	 */
	PROJECT_GETH_API TArray<FRoundTripReport> RoundTripSaveDirectory(const FString& DirPath);

	/** Default MEA save directory for the current user, or empty if absent. */
	PROJECT_GETH_API FString FindDefaultSaveDirectory();
}