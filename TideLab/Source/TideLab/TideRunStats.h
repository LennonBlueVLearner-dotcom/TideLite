#pragma once

#include "CoreMinimal.h"
#include "CoreGlobals.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "TideKernel.h"

// Instantiated only by TideLab's benchmark. All calls are on the game thread.
// Intervals are measured between actor ticks, not between display presentations.
struct FTideRunStats
{
    void Reset(const FString& Label, float WarmupSeconds, float DurationSeconds)
    {
        *this = FTideRunStats{};
        Name = Label.Left(96);
        for (int32 I = 0; I < Name.Len(); ++I)
        {
            if (Name[I] < TEXT(' ')) Name[I] = TEXT('_');
        }
        Warmup = FMath::IsFinite(WarmupSeconds) ? FMath::Max(0.f, WarmupSeconds) : 0.f;
        Duration = FMath::IsFinite(DurationSeconds) ? FMath::Max(.001f, DurationSeconds) : 30.f;
        bCSV = FParse::Param(FCommandLine::Get(), TEXT("TideCSV"));
        const int32 ExpectedFrames = int32(FMath::Min(Duration, 300.0) * 144) + 1;
        FrameMs.Reserve(ExpectedFrames);
        UpdateUs.Reserve(ExpectedFrames);
        if (bCSV) Rows.Reserve(ExpectedFrames);
        bRunning = true;
    }

    // Call every frame, passing -1 on frames that did not submit water geometry.
    // The return value is true exactly once for each completed measurement.
    bool Record(float DeltaSeconds, double UpdateUsOrMinusOne, const tide::Ocean& Sim)
    {
        if (!bRunning) return false;
        const double Now = FPlatformTime::Seconds();
        if (FirstTime < 0) FirstTime = Now;
        if (StartTime < 0)
        {
            // Drop the entire interval crossing the warm-up boundary.
            if (Now - FirstTime >= Warmup) StartTime = LastTime = Now;
            return false;
        }
        if (Now <= LastTime) return false;

        const double IntervalMs = (Now - LastTime) * 1000.0;
        LastTime = Now;
        FrameMs.Add(IntervalMs);
        const double GameDt = FMath::IsFinite(DeltaSeconds) ? DeltaSeconds : 0.f;
        GameSeconds += GameDt;
        const bool bUpdated = UpdateUsOrMinusOne >= 0 && FMath::IsFinite(UpdateUsOrMinusOne);
        if (bUpdated)
        {
            UpdateUs.Add(UpdateUsOrMinusOne);
            PeakVisits = FMath::Max(PeakVisits, Sim.stats.visits);
            Skipped += Sim.stats.skipped;
            bool bAll = true;
            for (int32 K = 0; K < 4; ++K)
            {
                Drawn[K] += Sim.stats.drawn[K];
                if (Sim.stats.drawn[K] > 0) ++HitUpdates[K];
                else bAll = false;
            }
            if (bAll) ++AllFour;
        }
        if (bCSV)
        {
            FRow& Row = Rows.AddDefaulted_GetRef();
            Row.WallMs = IntervalMs;
            Row.GameMs = GameDt * 1000.0;
            if (bUpdated)
            {
                Row.Us = UpdateUsOrMinusOne;
                Row.Visits = Sim.stats.visits;
                Row.Skipped = Sim.stats.skipped;
                for (int32 K = 0; K < 4; ++K) Row.Events[K] = Sim.stats.drawn[K];
            }
        }
        if (Now - StartTime < Duration) return false;
        bRunning = false;
        // Sorting, text formatting and file I/O are outside the sample window.
        FrameMs.Sort();
        UpdateUs.Sort();
        if (bCSV) WriteCSV();
        LogSummary(Now - StartTime, Sim);
        return true;
    }

private:
    struct FRow
    {
        double WallMs = 0, GameMs = 0, Us = -1;
        int32 Visits = 0, Skipped = 0, Events[4] = {};
    };
    FString Name;
    TArray<double> FrameMs, UpdateUs;
    TArray<FRow> Rows;
    double Warmup = 0, Duration = 0, FirstTime = -1, StartTime = -1, LastTime = -1;
    double GameSeconds = 0;
    int32 PeakVisits = 0, Skipped = 0, AllFour = 0;
    int32 Drawn[4] = {}, HitUpdates[4] = {};
    bool bRunning = false, bCSV = false;

    // Nearest rank, using a one-based rank and a zero-based array.
    static double Percentile(const TArray<double>& Sorted, int32 Percent)
    {
        return Sorted[int32((int64(Sorted.Num()) * Percent - 1) / 100)];
    }

    void LogSummary(double Seconds, const tide::Ocean& Sim) const
    {
        const FString Escaped = Name.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\""), TEXT("\\\""));
        FString Result = FString::Printf(
            TEXT("{\"label\":\"%s\",\"seconds\":%.6f,\"game_seconds\":%.6f,\"frames\":%d,\"fps\":%.3f"),
            *Escaped, Seconds, GameSeconds, FrameMs.Num(), FrameMs.Num() / Seconds);
        Result.Appendf(
            TEXT(",\"frame_p50_ms\":%.4f,\"frame_p95_ms\":%.4f,\"frame_p99_ms\":%.4f,\"frame_max_ms\":%.4f"),
            Percentile(FrameMs, 50), Percentile(FrameMs, 95), Percentile(FrameMs, 99), FrameMs.Last());
        Result.Appendf(TEXT(",\"updates\":%d,\"update_hz\":%.3f"), UpdateUs.Num(), UpdateUs.Num() / Seconds);
        if (UpdateUs.Num() > 0)
        {
            Result.Appendf(TEXT(",\"update_p50_us\":%.3f,\"update_p95_us\":%.3f"),
                Percentile(UpdateUs, 50), Percentile(UpdateUs, 95));
        }
        else Result += TEXT(",\"update_p50_us\":null,\"update_p95_us\":null");
        Result.Appendf(TEXT(",\"target_hz\":%.3f,\"side\":%d,\"visit_limit\":%d,\"peak_visits\":%d,\"skipped\":%d"),
            double(Sim.config.hz), Sim.side, Sim.config.visits, PeakVisits, Skipped);
        // Counts refer to dispatched events and updates containing them, in Kind order.
        // Neither count asserts that a player could see the resulting disturbance.
        Result.Appendf(TEXT(",\"drawn\":[%d,%d,%d,%d],\"hit_updates\":[%d,%d,%d,%d],\"all4_updates\":%d}"),
            Drawn[0], Drawn[1], Drawn[2], Drawn[3],
            HitUpdates[0], HitUpdates[1], HitUpdates[2], HitUpdates[3], AllFour);
        UE_LOG(LogTemp, Display, TEXT("TIDELITE_RESULT %s"), *Result);
    }

    void WriteCSV() const
    {
        const FString Directory = FPaths::Combine(FPaths::ProfilingDir(), TEXT("TideLite"));
        IFileManager::Get().MakeDirectory(*Directory, true);
        const FString Prefix = FString(TEXT("Tide_")) + FPaths::MakeValidFileName(Name, TEXT('_')) + TEXT("_");
        const FString File = FPaths::CreateTempFilename(*Directory, *Prefix, TEXT(".csv"));
        FString Data = TEXT("frame,frame_ms,game_ms,update_us,visits,skipped,boat,dolphin,crate,swimmer\n");
        int32 Index = 0;
        for (const FRow& Row : Rows)
        {
            Data.Appendf(TEXT("%d,%.6f,%.6f,"), ++Index, Row.WallMs, Row.GameMs);
            if (Row.Us >= 0) Data.Appendf(TEXT("%.3f"), Row.Us);
            Data.Appendf(TEXT(",%d,%d,%d,%d,%d,%d\n"), Row.Visits, Row.Skipped,
                Row.Events[0], Row.Events[1], Row.Events[2], Row.Events[3]);
        }
        if (FFileHelper::SaveStringToFile(Data, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
        {
            UE_LOG(LogTemp, Display, TEXT("TIDELITE_CSV %s"), *File);
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("TIDELITE_CSV_FAILED %s"), *File);
        }
    }
};
