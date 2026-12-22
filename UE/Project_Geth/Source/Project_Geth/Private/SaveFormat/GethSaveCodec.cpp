// Copyright (c) 2026 Ætherknot. SPDX-License-Identifier: MIT

#include "SaveFormat/GethSaveCodec.h"
#include "SaveFormat/GethSaveFormat.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	uint64 ReadLe(const TArray<uint8>& D, int64 Offset, int32 Count)
	{
		uint64 V = 0;
		for (int32 I = 0; I < Count; ++I)
		{
			const int64 Idx = Offset + I;
			if (Idx < 0 || Idx >= D.Num()) return 0;
			V |= static_cast<uint64>(D[Idx]) << (8 * I);
		}
		return V;
	}

	std::vector<uint8_t> ToStdVector(const TArray<uint8>& D, int64 Offset, int32 Count)
	{
		std::vector<uint8_t> Out;
		if (Count <= 0) return Out;
		Out.reserve(Count);
		for (int32 I = 0; I < Count; ++I)
		{
			const int64 Idx = Offset + I;
			if (Idx >= 0 && Idx < D.Num()) Out.push_back(D[Idx]);
		}
		return Out;
	}
}

namespace geth
{
	FString FRoundTripReport::ToString() const
	{
		if (!bOk)
		{
			return FString::Printf(TEXT("%s: FAILED %s"), *FilePath, *Error);
		}
		return FString::Printf(
			TEXT("%s: ok body=%lld emit=%lld diffs=%lld agents=%d heaps=%d bundles=%d metaCRC=%s dataCRC=%s"),
			*FilePath,
			static_cast<long long>(BodyBytes),
			static_cast<long long>(EmitBytes),
			static_cast<long long>(DiffCount),
			AgentCount, HeapCount, BundleCount,
			bMetaCrcOk ? TEXT("OK") : TEXT("BAD"),
			bDataCrcOk ? TEXT("OK") : TEXT("BAD"));
	}

	FRoundTripReport RoundTripSaveFile(const FString& FilePath)
	{
		FRoundTripReport Report;
		Report.FilePath = FilePath;

		TArray<uint8> Data;
		if (!FFileHelper::LoadFileToArray(Data, *FilePath))
		{
			Report.Error = TEXT("could not read file");
			return Report;
		}
		if (Data.Num() < 22)
		{
			Report.Error = TEXT("file too small for an FBCHUNKS header");
			return Report;
		}

		const uint64 Magic = ReadLe(Data, 0, 8);
		if (Magic != 0x534B4E5548434246ull)
		{
			Report.Error = TEXT("not an FBCHUNKS container");
			return Report;
		}

		const int64 MetaLen = static_cast<int64>(ReadLe(Data, 10, 4));
		const int64 DataLen = static_cast<int64>(ReadLe(Data, 14, 4));

		// Invariant: both lengths include their own 4-byte CRC prefix.
		if (18 + MetaLen + DataLen != static_cast<int64>(Data.Num()))
		{
			Report.Error = FString::Printf(
				TEXT("length arithmetic: 18+%lld+%lld != %lld"),
				static_cast<long long>(MetaLen),
				static_cast<long long>(DataLen),
				static_cast<long long>(Data.Num()));
			return Report;
		}

		const uint32 MetaCrcStored = static_cast<uint32>(ReadLe(Data, 18, 4));
		const uint32 DataCrcStored = static_cast<uint32>(ReadLe(Data, 18 + MetaLen, 4));

		const std::vector<uint8_t> MetaPayload = ToStdVector(Data, 22, static_cast<int32>(MetaLen) - 4);
		Report.bMetaCrcOk = (crc32(MetaPayload.data(), MetaPayload.size(), 0x12345678u) == MetaCrcStored);

		// dataLen includes its CRC prefix, so the bitstream payload is DataLen-4 bytes.
		const std::vector<uint8_t> Body = ToStdVector(Data, 18 + MetaLen + 4, static_cast<int32>(DataLen) - 4);
		Report.bDataCrcOk = (crc32(Body.data(), Body.size(), 0x12345678u) == DataCrcStored);

		Report.BodyBytes = static_cast<int64>(Body.size());

		SaveModel Model;
		try
		{
			Model = parse_body(Body);
		}
		catch (const std::exception& E)
		{
			Report.Error = FString::Printf(TEXT("parse threw: %hs"), E.what());
			return Report;
		}
		catch (...)
		{
			Report.Error = TEXT("parse threw a non-standard exception");
			return Report;
		}

		std::vector<uint8_t> Emit;
		try
		{
			Emit = write_body(Model);
		}
		catch (const std::exception& E)
		{
			Report.Error = FString::Printf(TEXT("write threw: %hs"), E.what());
			return Report;
		}
		catch (...)
		{
			Report.Error = TEXT("write threw a non-standard exception");
			return Report;
		}

		Report.EmitBytes = static_cast<int64>(Emit.size());
		Report.AgentCount  = static_cast<int32>(Model.agents.size());
		Report.HeapCount   = static_cast<int32>(Model.heaps.size());
		Report.BundleCount = static_cast<int32>(Model.bundles.size());

		int64 Diffs = 0;
		const size_t Shared = FMath::Min(Emit.size(), Body.size());
		for (size_t I = 0; I < Shared; ++I)
		{
			if (Emit[I] != Body[I]) ++Diffs;
		}
		Diffs += FMath::Abs(static_cast<int64>(Emit.size()) - static_cast<int64>(Body.size()));
		Report.DiffCount = Diffs;

		Report.bOk = (Diffs == 0) && Report.bMetaCrcOk && Report.bDataCrcOk;
		if (!Report.bOk && Report.Error.IsEmpty())
		{
			Report.Error = FString::Printf(TEXT("round-trip mismatch: diffs=%lld"), static_cast<long long>(Diffs));
		}
		return Report;
	}

	FString FindDefaultSaveDirectory()
	{
		// Explicit override wins.
		const FString Override = FPlatformMisc::GetEnvironmentVariable(TEXT("GETH_SAVE_DIR"));
		if (!Override.IsEmpty() && IFileManager::Get().DirectoryExists(*Override))
		{
			return Override;
		}

		const TArray<FString> Candidates = {
			FPaths::Combine(FPlatformProcess::UserHomeDir(), TEXT("Documents/Bioware/Mass Effect Andromeda/Save")),
			FPaths::Combine(FPlatformProcess::UserHomeDir(), TEXT("OneDrive/Documents/Bioware/Mass Effect Andromeda/Save")),
		};

		for (const FString& Candidate : Candidates)
		{
			if (IFileManager::Get().DirectoryExists(*Candidate))
			{
				return Candidate;
			}
		}
		return FString();
	}

	TArray<FRoundTripReport> RoundTripSaveDirectory(const FString& DirPath)
	{
		TArray<FRoundTripReport> Reports;
		if (!IFileManager::Get().DirectoryExists(*DirPath))
		{
			return Reports;
		}

		TArray<FString> Files;
		IFileManager::Get().IterateDirectory(
			*DirPath,
			[&Files](const TCHAR* FilenameOrDirectory, bool bIsDirectory) -> bool
			{
				if (!bIsDirectory) Files.Add(FilenameOrDirectory);
				return true;
			});

		for (const FString& FullPath : Files)
		{
			// IterateDirectory hands back full paths, not bare names.
			FRoundTripReport Report = RoundTripSaveFile(FullPath);
			// Files that are not SaveData payloads are expected, not failures.
			// ProfOpts/GstAudio are not FBCHUNKS at all; the two bare ProfOpts
			// files are FBCHUNKS-wrapped but carry a non-SaveData body.
			if (Report.Error == TEXT("not an FBCHUNKS container")
				|| Report.Error == TEXT("parse threw: bad magic"))
			{
				continue;
			}
			Reports.Add(MoveTemp(Report));
		}
		return Reports;
	}
}