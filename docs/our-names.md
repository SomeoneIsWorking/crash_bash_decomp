# The port's names

The Crash Bash port ([psx-crash-bash](https://github.com/SomeoneIsWorking/psx-crash-bash)) wrote these names before it read
this decomp. The decomp's names stay; the port takes them when its address constants are generated from the symbol files. An
address inside a function or a structure has no name of its own in a map and is described instead.

| address | port | here |
|---|---|---|
| `0x80010158` | `kApplicationMain` | `shell_init` (main) |
| `0x80010278` | `kInitialStatePresent` | `shell_render_dcache` (main) |
| `0x80010394` | `kInitialStateUpdate` | `shell_update` (main) |
| `0x800103A4` | `kPerFramePumpReturn` | the return into `shell_update` after `loader_update` |
| `0x80010410` | `kInitialStateEnter` | `shell_start_engine` (main) |
| `0x800110A8` | `kHeapFree` | `mal_free` (main) |
| `0x8001231C` | `kLoadPump` | `loader_update` (main) |
| `0x80014540` | `kDeriveView` | `cam_build_view` (main) |
| `0x8001463C` | `kAngle` | `get_angle` (main) |
| `0x80015590` | `kRandomTo` | `Random` (main) |
| `0x80018B08` | `kSelectDrawContext` | `gfx_set_viewport` (main) |
| `0x80018F3C` | `kEntityComponentAlloc` | `eng_add_subs` (main) |
| `0x80019A60` | `kModelDraw` | `draw_object_model` (main) |
| `0x8001ACC0` | `kRootTransform` | `gfx_object_matrix` (main) |
| `0x8001C298` | `kEngineRender` | `eng_render` (main) |
| `0x8001C2C0` | `kEngineRenderSubs` | `eng_render_subs` (main) |
| `0x8001C448` | `kTextComponentDraw` | `posdst_flash` (main) |
| `0x8001C690` | `kPanelComponentDraw` | `draw_nas_model` (main) |
| `0x8001C7FC` | `kQuadComponentDraw` | `draw_nas_model_flags` (main) |
| `0x8001D3B0` | `kBufferComponentInit` | `subs_init_array` (main) |
| `0x8001D48C` | `kListComponentAlloc` | `subs_alloc_list` (main) |
| `0x8001D6B4` | `kPlacedComponentAlloc` | `mapenv_place_subs` (main) |
| `0x8001E0A8` | `kPlacedComponentInit` | `mapscene_place_subs` (main) |
| `0x8001E588` | `kSceneTransitionRequest` | `set_fade` (main) |
| `0x8001F604` | `kBindChannel` | `emit_particle` (main) |
| `0x80020344` | `kSlerp` | `quat_slerp` (main) |
| `0x8002128C` | `kAnimationNodeCreateType5` | `init_sub_thread` (main) |
| `0x8002147C` | `kAdvanceChannel` | `vel_update` (main) |
| `0x80021798` | `kAnimationNodeCreateType3` | `init_entity_thread` (main) |
| `0x80021A1C` | `kAnimationNodeCreateType0` | `init_model_thread` (main) |
| `0x80021DD4` | `kResolveTrack` | `get_script_track` (main) |
| `0x80022660` | `kEmitEvent` | `PlaySfx` (main) |
| `0x80022A3C` | `kSpawnEffect` | `CreateNAS` (main) |
| `0x800270B0` | `kRetireObject` | `KillTriggerNas` (main) |
| `0x80027144` | `kUpdateReturnPc` | the return into `RunModules`' loop from the update |
| `0x80027154` | `kPresentReturnPc` | the return into it from the render |
| `0x8002718C` | `kGameMain` | `machine_init` (main) |
| `0x800272AC` | `kDisplayFrame` | `FlipScreen` (main) |
| `0x80027790` | `kCdFileRead` | `cd_read` (main) |
| `0x80028F28` | `kTextureScroll` | `texture_update_scroll` (main) |
| `0x8002D4F4` | `kCdLicenseStartup` | `modchip_step` (main) |
| `0x80030220` | `kGpuClearTable` | `ClearOTagR_impl` (`configs/USA/port.txt`) |
| `0x8003126C` | `kGpuTimeoutArm` | `gpu_timeout_arm` (`configs/USA/port.txt`) |
| `0x800312A0` | `kGpuTimeoutCheck` | `gpu_timeout_check` (`configs/USA/port.txt`) |
| `0x8003165C` | `kGpuTransfer` | `MoveImage2` (main) |
| `0x800320EC` | `kVSync` | `VSync` (main) |
| `0x80032490` | `kSquareRoot` | `csqrt` (main) |
| `0x80032F3C` | `kAbsolute` | `abs` (main) |
| `0x80033494` | `kGteInitialization` | `InitGeom` (main) |
| `0x800349AC` | `kCdDriveReady` | `CdDiskReady` (main) |
| `0x80034B8C` | `kCdInitHandshake` | `CdInit_handshake` (`configs/USA/port.txt`) |
| `0x80034C6C` | `kCdSearchFile` | `CdSearchFile` (main) |
| `0x8003B15C` | `kExitCriticalSection` | `ExitCriticalSection` (main) |
| `0x8003B17C` | `kChangeClearPad` | `ChangeClearPAD` (main) |
| `0x8003B19C` | `kEnterCriticalSection` | `EnterCriticalSection` (main) |
| `0x8003E6B0` | `kCdSync` | `CD_sync` (main) |
| `0x8003EBF8` | `kCdCommand` | `CD_cw` (main) |
| `0x800486DC` | `kMemoryCardStartup` | `InitCARD` (main) |
| `0x8004B9B8` | `kCardInitialized` | `ReadInitPadFlag` (main) |
| `0x8004BC3C` | `kInitializeCardBios` | `InitCARD2` (main) |
| `0x8004BC4C` | `kResetCardState` | `_patch_card_info` (main) |
| `0x8004BD28` | `kInstallCardHandler` | `_patch_card` (main) |
| `0x8004BDBC` | `kInstallCardDevice` | `_patch_card2` (main) |
| `0x8004BE2C` | `kInstallCardVector` | `_copy_memcard_patch` (main) |
| `0x8004DDD0` | `kArenaTable` | `ModeTypes` (main) |
| `0x8004E0B8` | `kInitialProcessState` | `ShellModules` (main) |
| `0x8004E0DC` | `kAppModeVtable`, `kApplicationDispatch` | `EngineModule` (main) |
| `0x8004E0E0` | `kDisplayFieldsPerFrame` | `VSyncRate` (main) |
| `0x8004E0E4` | `kFrameTimerSample` | `LastFlipVSync` (main) |
| `0x8004E0E8` | `kFrameHeapWorkTicks` | `MalMoveVSyncs` (main) |
| `0x8004E0EC` | `kFrameHeapBudgetSpent` | `MalMoveWords` (main) |
| `0x8004E0F0` | `kFrameHeap` | `MainHeap` (main) |
| `0x80050008` | `kApplicationDescriptor` | `DatIndex[991]`: the engine's file |
| `0x80050628` | `kLoadCooldownWord` | `Loader` (main) |
| `0x8005062C` | `kLoadReadActiveWord` | `Loader.flag`: a read is running |
| `0x80050634` | `kLoadQueueHeadWord` | `Loader.head` |
| `0x800569AC` | `kRenderStateModelDepthCue` | `RenderState.modelDp` |
| `0x800569D8` | `kDrawOtBase` | `RenderState.ot` |
| `0x80058ACC` | `kRenderComponentPool` | `next_sub` (main) |
| `0x80058B70` | `kAnimationNodeFreeList` | `ScriptList` (main) |
| `0x8005A624` | `kPauseFlags` | `GamePause` (main) |
| `0x8005A648` | `kArenaMode`, `kSceneMode` | `GameMode` (main) |
| `0x8005A64A` | `kArenaCursorPage` | `GameArena` (main) |
| `0x8005A64B` | `kArenaCursorIndex` | `GameArenaLevel` (main) |
| `0x8005B648` | `kCurrentProcessState` | `CurrentModule` (main) |
| `0x8005B68C` | `kOrderingTablePointer` | `cdb` (main) |
| `0x8005B690` | `kDisplayIndex` | `FrameCount` (main) |
| `0x8005B698` | `kDisplayDescriptor` | `ScreenRect` (main) |
| `0x8005B790` | `kOrderingTableA` | `DrawBuffers` (main) |
| `0x8005F79C` | `kOrderingTableB` | `DrawBuffers[1]` |
| `0x800637A8` | `kVideoMode` | `VideoMode` (main) |
| `0x800637B4` | `kCdReadActive` | `CdReadStatus` (main) |
| `0x800637B8` | `kCdBaseLba` | `ArchiveSector` (main) |
| `0x800643E8` | `kDisplayResource` | `DebugFontStream` (main) |
| `0x80067894` | `kCdLicenseState` | `ModchipState` (main) |
| `0x8006794C` | `kGpuDriver` | `GpuDriver` (`configs/USA/port.txt`) |
| `0x800679F4` | `kGpuTransferCommand` | `GpuMoveCommand` (`configs/USA/port.txt`) |
| `0x80067A90` | `kGpuTimeoutDeadline` | `GpuTimeoutDeadline` (`configs/USA/port.txt`) |
| `0x80067A94` | `kGpuTimeoutCount` | `GpuTimeoutCount` (`configs/USA/port.txt`) |
| `0x80068BD4` | `kSineTable` | `rcossin_tbl` (main) |
| `0x8006D8DC` | `kVblankCounter` | `Vcount` (in `docs/`) |
| `0x800798A4` | `kDrawLevelHud` | `DrawLevelHud` (engine) |
| `0x8007A164` | `kDrawLevelHudEnd` | `LevelRequirementMet` (engine) |
| `0x8007EB68` | `kBootStaticComponentInit` | `InitCountdown` (engine) |
| `0x8008ADA4` | `kAnimateChannels` | `UpdateFxEmitter` (engine) |
| `0x8008BB48` | `kObjectUpdate` | `PlotScriptFX` (engine) |
| `0x8008BCA8` | `-` | a call's return inside `PlotScriptFX` |
| `0x8008C26C` | `-` | a call's return inside `PlotScriptFX` |
| `0x8008E5BC` | `kBootLogoUpdate` | `UpdateIntro` (engine) |
| `0x80093DFC` | `kCardFadeInReturnAddress` | the return after the card's fade-in |
| `0x8009421C` | `kRenderLoadingScreen` | `RenderLoadingScreen` (engine) |
| `0x80094248` | `kViewportReturnAddress` | the return after `gfx_set_viewport` in `RenderLoadingScreen` |
| `0x8009AD94` | `kBootStaticComponent` | `counter_sub` (engine) |
| `0x8009D52C` | `kPlayerSlots` | `Heroes` (engine) |
| `0x8009D6F4` | `kConfigurationTablePointer` | `HeroHooks.RunSpeeds` |
| `0x8009E194` | `kAnimationRetired` | `ScriptFxOn` (engine) |
| `0x8009E5DC` | `kArenaSelection` | `NextGameMode` (engine) |
| `0x8009EB84` | `kTournamentMatchScreen` | `TournamentSelect` (engine) |
| `0x8009F644` | `kSceneTransitionClock` | `ScreenFade` (engine) |
| `0x8009F658` | `kSceneTransition` | `ProcessControl` (engine) |
| `0x8009F720` | `kModeScene` | `RetryProcess` (engine) |
| `0x8009F8A4` | `kMenuSceneTransition` | `MenuProcessControl` (engine) |
| `0x8009F8BC` | `kLoadingViewport` | `LoadingViewport` (engine) |
| `0x800A00DC` | `kBootLogoHandoffState` | `LevelLoadProcess` (engine) |
| `0x800A0158` | `kLevelLoadStage` | `LevelLoadStage` (engine) |
| `0x800A016C` | `kLoadingCamera` | `LoadingCamera` (engine) |
| `0x800A0C74` | `kBootScratchComponent` | `SceneMarkSub` (engine) |
| `0x800B5360` | `kModeAccept` | `RaceAI_SteerAhead` (race) / `MenuChainStart` (titles) |
| `0x800B53C8` | `kModeAcceptReturnPc` | a call's return inside `MenuChainStart` |
| `0x800B6CF4` | `kSelectBattleTypeEnter` | `LevelSelectInit` (titles) |
| `0x800B7458` | `kSelectBattleTypeUpdate` | `LevelSelectUpdate` (titles) |
| `0x800B95F0` | `kModeCursor` | `BashFirePowerup` (bash) / `MainMenuCursor` (titles) |
| `0x800BA324` | `kArenaPageTable` | `BattleArenas` (titles) |
| `0x800BA328` | `kArenaPageCounts` | `BattleArenas` + 4: the page counts |
| `0x800BA72C` | `kSelectBattleTypeBattleScreen` | `LevelSelect` (titles) |
| `0x800C0888` | `kContactUpdate` | `PolarIceHit` (polar) |
| `0x800D6010` | `kContactTable` | `PolarIceObjects` (polar) |
