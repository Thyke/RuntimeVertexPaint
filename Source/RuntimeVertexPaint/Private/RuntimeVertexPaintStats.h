// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#pragma once

#include "Stats/Stats.h"

DECLARE_STATS_GROUP(TEXT("Runtime Vertex Paint"), STATGROUP_RuntimeVertexPaint, STATCAT_Advanced);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Apply paint"), STAT_RVPApply, STATGROUP_RuntimeVertexPaint, );
DECLARE_CYCLE_STAT_EXTERN(TEXT("Build geometry"), STAT_RVPBuild, STATGROUP_RuntimeVertexPaint, );
DECLARE_CYCLE_STAT_EXTERN(TEXT("Submit colors"), STAT_RVPSubmit, STATGROUP_RuntimeVertexPaint, );
DECLARE_DWORD_ACCUMULATOR_STAT_EXTERN(TEXT("Changed vertices"), STAT_RVPChanged, STATGROUP_RuntimeVertexPaint, );
DECLARE_MEMORY_STAT_EXTERN(TEXT("Cached geometry"), STAT_RVPCacheBytes, STATGROUP_RuntimeVertexPaint, );
