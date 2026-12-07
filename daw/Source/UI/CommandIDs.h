#pragma once

namespace thinkin::CommandIDs
{
    enum
    {
        newProject = 0x2000, openProject, saveProject, saveProjectAs,
        importAudio, importMidi, importAaf, importLogicFolder, importLogicPackage,
        exportStems, exportMidi, bounceMix,
        audioSettings, pluginManager,

        undo, redo, deleteSelection, splitAtPlayhead, selectAll, repeatRegion, muteRegion,

        newAudioTrack, newInstrumentTrack, deleteTrack, muteTrack, soloTrack, armTrack,

        play, stop, record, toggleCycle, toggleMetronome, goToStart, previousBar, nextBar,
        cycleToSelection,

        toggleInspector, toggleMixer, togglePianoRoll, zoomIn, zoomOut,

        toolPointer, toolPencil, toolScissors, toolEraser,

        // ---- added to match Logic's default key commands
        importAny, exportTrack,
        recordToggle, pause, fastRewind, fastForward, goToLeftLocator, goToRightLocator, goToPosition,
        roundedCycleToSelection, playFromSelection, moveLocatorsForward, moveLocatorsBackward,
        doubleCycle, halveCycle, goToSelectionStart, goToSelectionEnd, goToEndOfLastRegion,

        createMarker, deleteMarker, previousMarker, nextMarker, setLocatorsByMarker,
        setLocatorsByPreviousMarker, setLocatorsByNextMarker, renameMarker, goToMarkerNumber,
        goToMarker1, goToMarker2, goToMarker3, goToMarker4, goToMarker5, goToMarker6, goToMarker7,
        goToMarker8, goToMarker9,

        clearSolo, muteOffAll, monitorTrack,

        cutRegions, copyRegions, pasteRegions, deselectAll, invertSelection, selectInsideLocators,
        selectPreviousTrack, selectNextTrack, selectPreviousRegion, selectNextRegion,
        togglePreviousRegion, toggleNextRegion,

        splitAtLocators, joinRegions, quantizeRegions, nudgeLeft, nudgeRight,
        transposeUp, transposeDown, transposeOctaveUp, transposeOctaveDown,
        moveRegionToPlayhead, toggleSnap,

        duplicateTrack, duplicateTrackWithContent, renameTrack,

        zoomVerticalIn, zoomVerticalOut, trackZoomIn, trackZoomOut, trackZoomReset, trackZoomResetAll,
        zoomToFit, zoomToFitLocators, waveformZoomIn, waveformZoomOut,
        pageLeft, pageRight, pageUp, pageDown, catchPlayhead,

        showToolMenu, openMixer, openPianoRoll, keyCommandsWindow,

        // ---- DMX and video tracks
        newDmxTrack, newVideoTrack, toggleDmxEditor, dmxSettings, openMovie, toggleMovieWindow, videoOnMainDisplay,

        // ---- MainStage mode
        toggleMainStage, mainStageLayout, mainStageEdit, mainStagePerform, newPatch, newPatchSet,

        openMainWindow,

        lastCommand   // keep last
    };
}
