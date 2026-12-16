// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#include "Modules/ModuleManager.h"
#include "RuntimeVertexPaintLog.h"
#include "RuntimeVertexPaintStats.h"

DEFINE_LOG_CATEGORY(LogRuntimeVertexPaint);
DEFINE_STAT(STAT_RVPApply);
DEFINE_STAT(STAT_RVPBuild);
DEFINE_STAT(STAT_RVPSubmit);
DEFINE_STAT(STAT_RVPChanged);
DEFINE_STAT(STAT_RVPCacheBytes);

class FRuntimeVertexPaintModule final : public IModuleInterface
{
};

IMPLEMENT_MODULE(FRuntimeVertexPaintModule, RuntimeVertexPaint)
