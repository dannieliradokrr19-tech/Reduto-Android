#include "../../main.h"
#include "RenderWare.h"
#include "../vendor/armhook//patch.h"
#include <dlfcn.h>

RsGlobalType* RsGlobal;

/* rwcore.h */
RwCamera* (*RwCameraBeginUpdate)(RwCamera* camera);
RwCamera* (*RwCameraShowRaster)(RwCamera * camera, void *pDev, RwUInt32 flags);

RwRaster* 	(*RwRasterCreate)(RwInt32 width, RwInt32 height, RwInt32 depth, RwInt32 flags);
RwBool 		(*RwRasterDestroy)(RwRaster * raster);
RwRaster* 	(*RwRasterGetOffset)(RwRaster *raster, RwInt16 *xOffset, RwInt16 *yOffset);
RwInt32 	(*RwRasterGetNumLevels)(RwRaster * raster);
RwRaster* 	(*RwRasterSubRaster)(RwRaster * subRaster, RwRaster * raster, RwRect * rect);
RwRaster* 	(*RwRasterRenderFast)(RwRaster * raster, RwInt32 x, RwInt32 y);
RwRaster* 	(*RwRasterRender)(RwRaster * raster, RwInt32 x, RwInt32 y);
RwRaster* 	(*RwRasterRenderScaled)(RwRaster * raster, RwRect * rect);
RwRaster* 	(*RwRasterPushContext)(RwRaster * raster);
RwRaster* 	(*RwRasterPopContext)(void);
RwRaster* 	(*RwRasterGetCurrentContext)(void);
RwBool 		(*RwRasterClear)(RwInt32 pixelValue);
RwBool 		(*RwRasterClearRect)(RwRect * rpRect, RwInt32 pixelValue);
RwRaster* 	(*RwRasterShowRaster)(RwRaster * raster, void *dev, RwUInt32 flags);
RwUInt8* 	(*RwRasterLock)(RwRaster * raster, RwUInt8 level, RwInt32 lockMode);
RwRaster* 	(*RwRasterUnlock)(RwRaster * raster);
RwUInt8* 	(*RwRasterLockPalette)(RwRaster * raster, RwInt32 lockMode);
RwRaster* 	(*RwRasterUnlockPalette)(RwRaster * raster);
RwImage* 	(*RwImageCreate)(RwInt32 width, RwInt32 height, RwInt32 depth);
RwBool 		(*RwImageDestroy)(RwImage * image);
RwImage* 	(*RwImageAllocatePixels)(RwImage * image);
RwImage* 	(*RwImageFreePixels)(RwImage * image);
RwImage* 	(*RwImageCopy)(RwImage * destImage, const RwImage * sourceImage);
RwImage* 	(*RwImageResize)(RwImage * image, RwInt32 width, RwInt32 height);
RwImage* 	(*RwImageApplyMask)(RwImage * image, const RwImage * mask);
RwImage* 	(*RwImageMakeMask)(RwImage * image);
RwImage* 	(*RwImageReadMaskedImage)(const RwChar * imageName, const RwChar * maskname);
RwImage* 	(*RwImageRead)(const RwChar * imageName);
RwImage* 	(*RwImageWrite)(RwImage * image, const RwChar * imageName);
RwImage* 	(*RwImageSetFromRaster)(RwImage *image, RwRaster *raster);
RwRaster* 	(*RwRasterSetFromImage)(RwRaster *raster, RwImage *image);
RwRaster* 	(*RwRasterRead)(const RwChar *filename);
RwRaster* 	(*RwRasterReadMaskedRaster)(const RwChar *filename, const RwChar *maskname);
RwImage* 	(*RwImageFindRasterFormat)(RwImage *ipImage, RwInt32 nRasterType, RwInt32 *npWidth, RwInt32 *npHeight, RwInt32 *npDepth,RwInt32 *npFormat);

/* rwlpcore.h */
RwReal 		(*RwIm2DGetNearScreenZ)(void);
RwReal 		(*RwIm2DGetFarScreenZ)(void);
RwBool 		(*RwRenderStateGet)(RwRenderState state, void *value);
RwBool 		(*RwRenderStateSet)(RwRenderState state, void *value);
RwBool 		(*RwIm2DRenderLine)(RwIm2DVertex *vertices, RwInt32 numVertices, RwInt32 vert1, RwInt32 vert2);
RwBool 		(*RwIm2DRenderTriangle)(RwIm2DVertex *vertices, RwInt32 numVertices, RwInt32 vert1, RwInt32 vert2, RwInt32 vert3 );
RwBool 		(*RwIm2DRenderPrimitive)(RwPrimitiveType primType, RwIm2DVertex *vertices, RwInt32 numVertices);
RwBool 		(*RwIm2DRenderIndexedPrimitive)(RwPrimitiveType primType, RwIm2DVertex *vertices, RwInt32 numVertices, RwImVertexIndex *indices, RwInt32 numIndices);

/* rtpng.h */
RwImage*	(*RtPNGImageWrite)(RwImage* image, const RwChar* imageName);
RwImage* 	(*RtPNGImageRead)(const RwChar* imageName);

RwBool (*RwTextureDestroy)(RwTexture* texture);
EmuGlReadPixelsFunction emu_glReadPixels = nullptr;
tCustomModelRwApi g_customModelRwApi{};
bool IsCustomModelRwApiReady()
{
    // Require only the entry points actually called by CustomModelLoader.
    // streamRead/createTxd/addTxdSlot/setPedClump are resolved for diagnostics
    // or handled by existing CTxdStore/CClumpModelInfo wrappers; making them
    // mandatory can disable the loader even when both asset readers are ready.
    return g_customModelRwApi.streamOpen &&
           g_customModelRwApi.streamClose &&
           g_customModelRwApi.streamFindChunk &&
           (g_customModelRwApi.clumpGtaStreamRead || g_customModelRwApi.clumpStreamRead) &&
           (g_customModelRwApi.txdGtaStreamRead || g_customModelRwApi.txdStreamRead);
}
void WriteMemory(uintptr_t dest, uintptr_t src, size_t size);
void InitRenderWareFunctions()
{
	FLog("Initializing RenderWare..");

	/* skeleton.h */
	RsGlobal = (RsGlobalType*)(g_libGTASA + (VER_x32 ? 0x009FC8FC : 0xC9B320));

	/* rwCore.h */
	*(void**)(&RwCameraBeginUpdate) 			= (void*)(CHook::getSym("_Z19RwCameraBeginUpdateP8RwCamera"));
	*(void**)(&RwCameraShowRaster)				= (void*)(CHook::getSym("_Z18RwCameraShowRasterP8RwCameraPvj"));
	*(void**)(&emu_glReadPixels)				= (void*)(CHook::getSym("_Z16emu_glReadPixelsiiiijjPv"));

	*(void **)(&RwRasterCreate) 				= (void*)(CHook::getSym("_Z14RwRasterCreateiiii"));
	*(void **)(&RwRasterDestroy) 				= (void*)(CHook::getSym("_Z15RwRasterDestroyP8RwRaster"));
	*(void **)(&RwRasterGetOffset) 				= (void*)(CHook::getSym("_Z17RwRasterGetOffsetP8RwRasterPsS1_"));
	*(void **)(&RwRasterGetNumLevels) 			= (void*)(CHook::getSym("_Z20RwRasterGetNumLevelsP8RwRaster"));
	*(void **)(&RwRasterSubRaster) 				= (void*)(CHook::getSym("_Z17RwRasterSubRasterP8RwRasterS0_P6RwRect"));
	*(void **)(&RwRasterRenderFast)				= (void*)(CHook::getSym("_Z18RwRasterRenderFastP8RwRasterii"));
	*(void **)(&RwRasterRender)					= (void*)(CHook::getSym("_Z14RwRasterRenderP8RwRasterii"));
	*(void **)(&RwRasterRenderScaled)			= (void*)(CHook::getSym("_Z20RwRasterRenderScaledP8RwRasterP6RwRect"));
	*(void **)(&RwRasterPushContext)			= (void*)(CHook::getSym("_Z19RwRasterPushContextP8RwRaster"));
	*(void **)(&RwRasterPopContext)				= (void*)(CHook::getSym("_Z18RwRasterPopContextv"));
	*(void **)(&RwRasterGetCurrentContext)		= (void*)(CHook::getSym("_Z25RwRasterGetCurrentContextv"));
	*(void **)(&RwRasterClear)					= (void*)(CHook::getSym("_Z13RwRasterCleari"));
	*(void **)(&RwRasterClearRect)				= (void*)(CHook::getSym("_Z17RwRasterClearRectP6RwRecti"));
	*(void **)(&RwRasterShowRaster)				= (void*)(CHook::getSym("_Z18RwRasterShowRasterP8RwRasterPvj"));
	*(void **)(&RwRasterLock)					= (void*)(CHook::getSym("_Z12RwRasterLockP8RwRasterhi"));
	*(void **)(&RwRasterUnlock)					= (void*)(CHook::getSym("_Z14RwRasterUnlockP8RwRaster"));
	*(void **)(&RwRasterLockPalette)			= (void*)(CHook::getSym("_Z19RwRasterLockPaletteP8RwRasteri"));
	*(void **)(&RwRasterUnlockPalette)			= (void*)(CHook::getSym("_Z21RwRasterUnlockPaletteP8RwRaster"));
	*(void **)(&RwImageCreate)					= (void*)(CHook::getSym("_Z13RwImageCreateiii"));
	*(void **)(&RwImageDestroy)					= (void*)(CHook::getSym("_Z14RwImageDestroyP7RwImage"));
	*(void **)(&RwImageAllocatePixels)			= (void*)(CHook::getSym("_Z21RwImageAllocatePixelsP7RwImage"));
	*(void **)(&RwImageFreePixels)				= (void*)(CHook::getSym("_Z17RwImageFreePixelsP7RwImage"));
	*(void **)(&RwImageCopy)					= (void*)(CHook::getSym("_Z11RwImageCopyP7RwImagePKS_"));
	*(void **)(&RwImageResize)					= (void*)(CHook::getSym("_Z13RwImageResizeP7RwImageii"));
	*(void **)(&RwImageApplyMask)				= (void*)(CHook::getSym("_Z16RwImageApplyMaskP7RwImagePKS_"));
	*(void **)(&RwImageMakeMask)				= (void*)(CHook::getSym("_Z15RwImageMakeMaskP7RwImage"));
	*(void **)(&RwImageReadMaskedImage)			= (void*)(CHook::getSym("_Z22RwImageReadMaskedImagePKcS0_"));
	*(void **)(&RwImageRead)					= (void*)(CHook::getSym("_Z11RwImageReadPKc"));
	*(void **)(&RwImageWrite)					= (void*)(CHook::getSym("_Z12RwImageWriteP7RwImagePKc"));
	*(void **)(&RwImageSetFromRaster)			= (void*)(CHook::getSym("_Z20RwImageSetFromRasterP7RwImageP8RwRaster"));
	*(void **)(&RwRasterSetFromImage)			= (void*)(CHook::getSym("_Z20RwRasterSetFromImageP8RwRasterP7RwImage"));
	*(void **)(&RwRasterRead)					= (void*)(CHook::getSym("_Z12RwRasterReadPKc"));
	*(void **)(&RwRasterReadMaskedRaster)		= (void*)(CHook::getSym("_Z24RwRasterReadMaskedRasterPKcS0_"));
	*(void **)(&RwImageFindRasterFormat)		= (void*)(CHook::getSym("_Z23RwImageFindRasterFormatP7RwImageiPiS1_S1_S1_"));

	/* rwlpcore.h */
	*(void **)(&RwIm2DGetNearScreenZ)			= (void*)(CHook::getSym("_Z20RwIm2DGetNearScreenZv"));
	*(void **)(&RwIm2DGetFarScreenZ)			= (void*)(CHook::getSym("_Z19RwIm2DGetFarScreenZv"));
	*(void **)(&RwRenderStateGet)				= (void*)(CHook::getSym("_Z16RwRenderStateGet13RwRenderStatePv"));
	*(void **)(&RwRenderStateSet)				= (void*)(CHook::getSym("_Z16RwRenderStateSet13RwRenderStatePv"));
	*(void **)(&RwIm2DRenderLine)				= (void*)(CHook::getSym("_Z23RwIm2DRenderLine_BUGFIXP14RwOpenGLVertexiii"));
	*(void **)(&RwIm2DRenderTriangle)			= (void*)(CHook::getSym("_Z27RwIm2DRenderTriangle_BUGFIXP14RwOpenGLVertexiiii"));
	*(void **)(&RwIm2DRenderPrimitive)			= (void*)(CHook::getSym("_Z28RwIm2DRenderPrimitive_BUGFIX15RwPrimitiveTypeP14RwOpenGLVertexi"));
	*(void **)(&RwIm2DRenderIndexedPrimitive)	= (void*)(CHook::getSym("_Z35RwIm2DRenderIndexedPrimitive_BUGFIX15RwPrimitiveTypeP14RwOpenGLVertexiPti"));

	/* rtpng.h */
	*(void **)(&RtPNGImageWrite)				= (void*)(CHook::getSym("_Z15RtPNGImageWriteP7RwImagePKc"));
	*(void **)(&RtPNGImageRead)					= (void*)(CHook::getSym("_Z14RtPNGImageReadPKc"));

	*(void**)(&RwTextureDestroy) 				= (void*)(CHook::getSym("_Z16RwTextureDestroyP9RwTexture"));

	// Optional GTA/RenderWare stream readers used by the custom-model loader.
	// Use dlsym directly: CHook::getSym exits the process when a symbol is absent.
	// These are diagnostics only; no function pointer is called until its ABI and
	// behavior are verified against the exact libGTASA build.
	// Resolve the functions confirmed in both bundled libGTASA ABIs.
	// Keep addresses untyped here: the dedicated loader will call them only
	// through wrappers whose signatures are checked against the disassembly.
	auto resolveModelSymbol = [](const char* symbol) -> void* {
		void* address = CHook::lib ? dlsym(CHook::lib, symbol) : nullptr;
		FLog("[VoltsModels] symbol %s: %s", symbol, address ? "FOUND" : "NOT_FOUND");
		return address;
	};

	g_customModelRwApi.streamOpen = resolveModelSymbol("_Z12RwStreamOpen12RwStreamType18RwStreamAccessTypePKv");
	g_customModelRwApi.streamRead = resolveModelSymbol("_Z12RwStreamReadP8RwStreamPvj");
	g_customModelRwApi.streamClose = resolveModelSymbol("_Z13RwStreamCloseP8RwStreamPv");
	g_customModelRwApi.streamFindChunk = resolveModelSymbol("_Z17RwStreamFindChunkP8RwStreamjPjS1_");
	g_customModelRwApi.clumpGtaStreamRead = resolveModelSymbol("_Z20RpClumpGtaStreamReadP8RwStream");
	g_customModelRwApi.clumpStreamRead = resolveModelSymbol("_Z17RpClumpStreamReadP8RwStream");
	g_customModelRwApi.txdGtaStreamRead = resolveModelSymbol("_Z28RwTexDictionaryGtaStreamReadP8RwStream");
	g_customModelRwApi.txdStreamRead = resolveModelSymbol("_Z25RwTexDictionaryStreamReadP8RwStream");
	g_customModelRwApi.addTxdSlot = resolveModelSymbol("_ZN9CTxdStore10AddTxdSlotEPKcS1_b");
	g_customModelRwApi.createTxd = resolveModelSymbol("_ZN9CTxdStore6CreateEi");
	g_customModelRwApi.setPedClump = resolveModelSymbol("_ZN13CPedModelInfo8SetClumpEP7RpClump");
	g_customModelRwApi.setClump = resolveModelSymbol("_ZN15CClumpModelInfo8SetClumpEP7RpClump");
	g_customModelRwApi.textureGetReadCallBack = resolveModelSymbol("_Z24RwTextureGetReadCallBackv");
	g_customModelRwApi.textureSetReadCallBack = resolveModelSymbol("_Z24RwTextureSetReadCallBackPFP9RwTexturePKcS2_E");
	g_customModelRwApi.textureGetFindCallBack = resolveModelSymbol("_Z24RwTextureGetFindCallBackv");
	g_customModelRwApi.textureSetFindCallBack = resolveModelSymbol("_Z24RwTextureSetFindCallBackPFP9RwTexturePKcE");
	g_customModelRwApi.texDictionaryFindNamedTexture = resolveModelSymbol("_Z31RwTexDictionaryFindNamedTextureP15RwTexDictionaryPKc");
	g_customModelRwApi.frameCreate = resolveModelSymbol("_Z13RwFrameCreatev");
	g_customModelRwApi.frameAddChild = resolveModelSymbol("_Z15RwFrameAddChildP7RwFrameS0_");
	g_customModelRwApi.frameUpdateObjects = resolveModelSymbol("_Z20RwFrameUpdateObjectsP7RwFrame");
	g_customModelRwApi.clumpForAllAtomics = resolveModelSymbol("_Z20RpClumpForAllAtomicsP7RpClumpPFP8RpAtomicS2_PvES3_");
	g_customModelRwApi.morphTargetCalcBoundingSphere = resolveModelSymbol("_Z31RpMorphTargetCalcBoundingSpherePK13RpMorphTargetP8RwSphere");
	g_customModelRwApi.frameGetName = resolveModelSymbol("_Z16GetFrameNodeNameP7RwFrame");
	g_customModelRwApi.frameSetName = resolveModelSymbol("_Z16SetFrameNodeNameP7RwFramePKc");

	FLog("[VoltsModels] custom RenderWare API %s",
		IsCustomModelRwApiReady() ? "READY" : "INCOMPLETE");
}