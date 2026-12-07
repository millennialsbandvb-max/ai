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

        toolPointer, toolPencil, toolScissors, toolEraser
    };
}
