cmake_minimum_required(VERSION 3.24)

project(MusicGraphDAW VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(MUSICGRAPHDAW_BUILD_APP "Build the native Windows app shell" ON)
option(MUSICGRAPHDAW_BUILD_TESTS "Build MusicGraphDAW tests" ON)
option(MUSICGRAPHDAW_BUILD_TOOLS "Build MusicGraphDAW command-line tools" ON)
option(MUSICGRAPHDAW_ENABLE_JUCE "Build optional JUCE integration targets" OFF)
option(MUSICGRAPHDAW_FETCH_JUCE "Fetch JUCE when MUSICGRAPHDAW_ENABLE_JUCE is ON and no local JUCE source/package is supplied" OFF)
set(MUSICGRAPHDAW_JUCE_SOURCE_DIR "" CACHE PATH "Optional path to a local JUCE checkout")
set(MUSICGRAPHDAW_JUCE_GIT_TAG "8.0.12" CACHE STRING "JUCE git tag used when MUSICGRAPHDAW_FETCH_JUCE is ON")

add_library(musicgraph_domain
    src/domain/musicgraph.cpp
)

target_include_directories(musicgraph_domain
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_features(musicgraph_domain PUBLIC cxx_std_20)

add_library(musicgraph_sf2_renderer
    src/engine/sf2_renderer.cpp
)
target_include_directories(musicgraph_sf2_renderer
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_compile_features(musicgraph_sf2_renderer PUBLIC cxx_std_20)

if(MUSICGRAPHDAW_ENABLE_JUCE)
    if(MUSICGRAPHDAW_JUCE_SOURCE_DIR)
        add_subdirectory("${MUSICGRAPHDAW_JUCE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/juce-local" EXCLUDE_FROM_ALL)
    else()
        find_package(JUCE CONFIG QUIET)
        if(NOT JUCE_FOUND)
            if(NOT MUSICGRAPHDAW_FETCH_JUCE)
                message(FATAL_ERROR
                    "MUSICGRAPHDAW_ENABLE_JUCE is ON, but JUCE was not found. "
                    "Set MUSICGRAPHDAW_JUCE_SOURCE_DIR, install a JUCE CMake package, "
                    "or configure with -DMUSICGRAPHDAW_FETCH_JUCE=ON.")
            endif()
            include(FetchContent)
            FetchContent_Declare(
                JUCE
                GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
                GIT_TAG ${MUSICGRAPHDAW_JUCE_GIT_TAG}
                GIT_SHALLOW TRUE
            )
            FetchContent_MakeAvailable(JUCE)
        endif()
    endif()

    juce_add_console_app(musicgraph_juce_smoke
        PRODUCT_NAME "MusicGraphDAW JUCE Smoke"
    )
    target_sources(musicgraph_juce_smoke PRIVATE
        tests/engine/juce_smoke_tests.cpp
    )
    target_link_libraries(musicgraph_juce_smoke PRIVATE
        musicgraph_domain
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_events
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
    )
    target_compile_definitions(musicgraph_juce_smoke PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_PLUGINHOST_VST3=1
    )

    if(MUSICGRAPHDAW_BUILD_TOOLS)
        juce_add_console_app(musicgraph_juce_offline_render
            PRODUCT_NAME "MusicGraphDAW JUCE Offline Render"
        )
        target_sources(musicgraph_juce_offline_render PRIVATE
            src/tools/juce_offline_render_main.cpp
        )
        target_link_libraries(musicgraph_juce_offline_render PRIVATE
            musicgraph_domain
            juce::juce_audio_basics
            juce::juce_audio_formats
            juce::juce_core
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags
        )
        target_compile_definitions(musicgraph_juce_offline_render PRIVATE
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
        )
    endif()

    if(MUSICGRAPHDAW_BUILD_APP)
        juce_add_gui_app(musicgraph_juce_app
            PRODUCT_NAME "MusicGraphDAW"
        )
        target_sources(musicgraph_juce_app PRIVATE
            src/app/juce_app_main.cpp
        )
        target_link_libraries(musicgraph_juce_app PRIVATE
            musicgraph_domain
            musicgraph_sf2_renderer
            juce::juce_audio_basics
            juce::juce_audio_devices
            juce::juce_audio_processors
            juce::juce_gui_extra
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags
        )
        target_compile_definitions(musicgraph_juce_app PRIVATE
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_PLUGINHOST_VST3=1
        )
    endif()

    juce_add_plugin(musicgraph_test_synth
        COMPANY_NAME "MusicGraphDAW"
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        PLUGIN_MANUFACTURER_CODE Mgda
        PLUGIN_CODE Mts1
        FORMATS VST3
        PRODUCT_NAME "MusicGraph Test Synth"
    )
    target_sources(musicgraph_test_synth PRIVATE
        src/plugins/test_synth/PluginProcessor.cpp
    )
    target_link_libraries(musicgraph_test_synth PRIVATE
        juce::juce_audio_processors
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
    )
    target_compile_definitions(musicgraph_test_synth PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
    )
    if(TARGET musicgraph_juce_app)
        add_dependencies(musicgraph_juce_app musicgraph_test_synth_VST3)
    endif()

    if(MUSICGRAPHDAW_BUILD_TOOLS)
        juce_add_console_app(musicgraph_vst3_offline_render
            PRODUCT_NAME "MusicGraphDAW VST3 Offline Render"
        )
        target_sources(musicgraph_vst3_offline_render PRIVATE
            src/tools/vst3_offline_render_main.cpp
        )
        target_link_libraries(musicgraph_vst3_offline_render PRIVATE
            musicgraph_domain
            juce::juce_audio_basics
            juce::juce_audio_formats
            juce::juce_audio_processors
            juce::juce_core
            juce::juce_events
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags
        )
        target_compile_definitions(musicgraph_vst3_offline_render PRIVATE
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_PLUGINHOST_VST3=1
        )
        add_dependencies(musicgraph_vst3_offline_render musicgraph_test_synth_VST3)

        juce_add_console_app(musicgraph_juce_device_smoke
            PRODUCT_NAME "MusicGraphDAW JUCE Device Smoke"
        )
        target_sources(musicgraph_juce_device_smoke PRIVATE
            src/tools/juce_device_smoke_main.cpp
        )
        target_link_libraries(musicgraph_juce_device_smoke PRIVATE
            musicgraph_domain
            juce::juce_audio_basics
            juce::juce_audio_devices
            juce::juce_core
            juce::juce_events
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags
        )
        target_compile_definitions(musicgraph_juce_device_smoke PRIVATE
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
        )

        juce_add_console_app(musicgraph_vst3_device_smoke
            PRODUCT_NAME "MusicGraphDAW VST3 Device Smoke"
        )
        target_sources(musicgraph_vst3_device_smoke PRIVATE
            src/tools/vst3_device_smoke_main.cpp
        )
        target_link_libraries(musicgraph_vst3_device_smoke PRIVATE
            musicgraph_domain
            juce::juce_audio_basics
            juce::juce_audio_devices
            juce::juce_audio_processors
            juce::juce_core
            juce::juce_events
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags
        )
        target_compile_definitions(musicgraph_vst3_device_smoke PRIVATE
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_PLUGINHOST_VST3=1
        )
        add_dependencies(musicgraph_vst3_device_smoke musicgraph_test_synth_VST3)
    endif()
endif()

if(MUSICGRAPHDAW_BUILD_TOOLS)
    add_executable(musicgraph_backend_readiness
        src/tools/backend_readiness_main.cpp
    )
    target_link_libraries(musicgraph_backend_readiness PRIVATE musicgraph_domain)
    target_include_directories(musicgraph_backend_readiness PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_compile_features(musicgraph_backend_readiness PRIVATE cxx_std_20)

    add_executable(musicgraph_sf2_offline_render
        src/tools/sf2_offline_render_main.cpp
    )
    target_link_libraries(musicgraph_sf2_offline_render PRIVATE musicgraph_sf2_renderer)
    target_compile_features(musicgraph_sf2_offline_render PRIVATE cxx_std_20)
endif()

if(MUSICGRAPHDAW_BUILD_TESTS)
    enable_testing()
    set(MUSICGRAPH_NATIVE_PRODUCTION_READINESS_ARTIFACT
        "${CMAKE_CURRENT_BINARY_DIR}/backend-readiness-native-production.json")
    set(MUSICGRAPH_CORPUS_MIGRATION_MANIFEST
        "${CMAKE_CURRENT_BINARY_DIR}/corpus-migration.json")
    set(MUSICGRAPH_CORPUS_MIGRATION_OUTPUT_DIR
        "${CMAKE_CURRENT_BINARY_DIR}/migrated-projects")
    set(MUSICGRAPH_MIGRATED_CORPUS_CODEX_BUNDLE_DIR
        "${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_migrated_corpus_codex_bundle")
    set(MUSICGRAPH_MIDI_IMPORT_PROJECT_ARTIFACT
        "${CMAKE_CURRENT_BINARY_DIR}/midi-import-project.graph.json")
    set(MUSICGRAPH_MIDI_IMPORT_ARRANGEMENT_PROJECTION_ARTIFACT
        "${CMAKE_CURRENT_BINARY_DIR}/midi-import-arrangement-projection.json")
    set(MUSICGRAPH_JUCE_APP_MIDI_IMPORT_CONTEXT_ARTIFACT
        "${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_midi_import_context_smoke.json")
    set(MUSICGRAPH_ARRANGEMENT_PROJECTION_ARTIFACT
        "${CMAKE_CURRENT_BINARY_DIR}/arrangement-projection.json")
    set(MUSICGRAPH_SEQUENCER_PROJECTION_SMOKE_REPORT
        "${CMAKE_CURRENT_BINARY_DIR}/sequencer-projection-smoke.json")
    set(MUSICGRAPH_SEQUENCER_CAPTURE_SMOKE_REPORT
        "${CMAKE_CURRENT_BINARY_DIR}/sequencer-capture-smoke.json")
    set(MUSICGRAPH_CORPUS_ARRANGEMENT_PROJECTION_MANIFEST
        "${CMAKE_CURRENT_BINARY_DIR}/corpus-arrangement-projections.json")
    set(MUSICGRAPH_CORPUS_ARRANGEMENT_PROJECTION_OUTPUT_DIR
        "${CMAKE_CURRENT_BINARY_DIR}/corpus-arrangement-projections")
    set(MUSICGRAPH_CORPUS_SEQUENCER_PROJECTION_SMOKE_MANIFEST
        "${CMAKE_CURRENT_BINARY_DIR}/corpus-sequencer-projection-smoke.json")
    set(MUSICGRAPH_CORPUS_SEQUENCER_PROJECTION_SMOKE_OUTPUT_DIR
        "${CMAKE_CURRENT_BINARY_DIR}/corpus-sequencer-projection-smoke")
    set(MUSICGRAPH_CORPUS_SEQUENCER_CAPTURE_SMOKE_MANIFEST
        "${CMAKE_CURRENT_BINARY_DIR}/corpus-sequencer-capture-smoke.json")
    set(MUSICGRAPH_CORPUS_SEQUENCER_CAPTURE_SMOKE_OUTPUT_DIR
        "${CMAKE_CURRENT_BINARY_DIR}/corpus-sequencer-capture-smoke")

    add_executable(musicgraph_domain_tests
        tests/domain/domain_tests.cpp
    )
    target_link_libraries(musicgraph_domain_tests PRIVATE musicgraph_domain)
    add_test(NAME musicgraph_domain_tests COMMAND musicgraph_domain_tests)

    add_executable(musicgraph_engine_tests
        tests/engine/engine_tests.cpp
    )
    target_link_libraries(musicgraph_engine_tests PRIVATE musicgraph_domain)
    target_include_directories(musicgraph_engine_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_compile_features(musicgraph_engine_tests PRIVATE cxx_std_20)
    add_test(NAME musicgraph_engine_tests COMMAND musicgraph_engine_tests)

    if(MUSICGRAPHDAW_BUILD_TOOLS)
        add_test(
            NAME musicgraph_backend_readiness_tool
            COMMAND musicgraph_backend_readiness
                --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-checkpoint.graph.json
                --backend win32-preview
        )
        add_test(
            NAME musicgraph_backend_readiness_gate
            COMMAND musicgraph_backend_readiness
                --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-checkpoint.graph.json
                --backend win32-preview
                --require-all-audible
                --require-no-fallback
        )
        add_test(
            NAME musicgraph_backend_readiness_native_production_gate
            COMMAND musicgraph_backend_readiness
                --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-native-production-readiness.graph.json
                --instrument-catalog ${CMAKE_CURRENT_SOURCE_DIR}/examples/instrument-catalog-smoke.json
                --backend native-production
                --require-all-audible
                --require-no-fallback
        )
        add_test(
            NAME musicgraph_backend_readiness_native_production_artifact
            COMMAND musicgraph_backend_readiness
                --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-native-production-readiness.graph.json
                --instrument-catalog ${CMAKE_CURRENT_SOURCE_DIR}/examples/instrument-catalog-smoke.json
                --backend native-production
                --output ${MUSICGRAPH_NATIVE_PRODUCTION_READINESS_ARTIFACT}
                --require-all-audible
                --require-no-fallback
        )
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/FluidR3_GM.sf2")
            add_test(
                NAME musicgraph_sf2_offline_render
                COMMAND musicgraph_sf2_offline_render
                    --sf2 ${CMAKE_CURRENT_SOURCE_DIR}/assets/FluidR3_GM.sf2
                    --bank 0
                    --preset 33
                    --midi-note 40
                    --velocity 96
                    --duration 0.25
                    --output ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_sf2_native_preview.wav
            )
        endif()
    endif()

    if(MUSICGRAPHDAW_ENABLE_JUCE)
        add_test(NAME musicgraph_juce_smoke COMMAND musicgraph_juce_smoke)
        if(MUSICGRAPHDAW_BUILD_TOOLS)
            add_test(
                NAME musicgraph_juce_offline_render
                COMMAND musicgraph_juce_offline_render
                    --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                    --output ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_render_smoke.wav
                    --sample-rate 44100
            )
            add_test(
                NAME musicgraph_vst3_offline_render
                COMMAND musicgraph_vst3_offline_render
                    --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                    --plugin $<TARGET_FILE:musicgraph_test_synth_VST3>
                    --output ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_vst3_render_smoke.wav
                    --sample-rate 44100
            )
            add_test(
                NAME musicgraph_juce_device_smoke
                COMMAND musicgraph_juce_device_smoke
                    --duration-ms 120
                    --inject-test-note
                    --allow-no-audio-device
            )
            if(MUSICGRAPHDAW_BUILD_APP)
                add_test(
                    NAME musicgraph_juce_app_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-vst3-audition.pending.json
                )
                add_test(
                    NAME musicgraph_juce_app_accept_proposal_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-vst3-audition.pending.json
                        --smoke-accept-proposal
                )
                add_test(
                    NAME musicgraph_juce_app_builtin_accept_proposal_snapshot_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-bassline.pending.json
                        --smoke-accept-proposal
                )
                add_test(
                    NAME musicgraph_juce_app_load_proposal_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --load-proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-vst3-audition.pending.json
                        --smoke-load-proposal
                )
                set(MUSICGRAPH_JUCE_APP_CODEX_LOAD_BUNDLE_DIR "${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_codex_load_bundle")
                set(MUSICGRAPH_JUCE_APP_CODEX_MANIFEST_CONTEXT_FIELDS [=[
  "structureContext": {
    "hasPrimitiveInventory": true,
    "hasRecursiveDecomposition": true,
    "pipelineFunctions": [
      "instantiate_complete_song",
      "decompose_song_root",
      "expand_section_container",
      "expand_subsection_skeleton",
      "resolve_role_layer",
      "resolve_leaf_material"
    ],
    "recursiveRoot": {
      "id": "song-root:fixture",
      "kind": "complete_song"
    }
  },
  "catalogContext": {
    "hasMusicalQuery": false,
    "hasQueryEvidence": false,
    "hasDetailEvidence": true,
    "hasNoteEvidence": true
  },
]=])
                file(MAKE_DIRECTORY "${MUSICGRAPH_JUCE_APP_CODEX_LOAD_BUNDLE_DIR}")
                configure_file(
                    ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-vst3-audition.pending.json
                    ${MUSICGRAPH_JUCE_APP_CODEX_LOAD_BUNDLE_DIR}/proposal.pending.json
                    COPYONLY
                )
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_LOAD_BUNDLE_DIR}/proposal-context.json" "{\n  \"schemaVersion\": \"musicgraph-proposal-context/v1\",\n  \"catalog\": {\n    \"detailEvidence\": [\n      {\n        \"songId\": \"mmx_test_fixture\",\n        \"matchingSections\": []\n      }\n    ]\n  }\n}\n")
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_LOAD_BUNDLE_DIR}/workflow.manifest.json" "{\n  \"contextFile\": \"proposal-context.json\",\n  \"expectedProposalFile\": \"proposal.pending.json\",\n  \"promptFile\": \"CODEX_PROMPT.md\",\n  \"request\": {\n    \"instrumentRole\": \"lead\",\n    \"prompt\": \"Audition a short lead proposal through the VST3 smoke fixture.\",\n    \"sectionId\": \"section:a\",\n    \"trackId\": \"track:vst3\"\n  },\n  \"requestId\": \"codex-proposal:section-a:track-vst3:fixture\",\n${MUSICGRAPH_JUCE_APP_CODEX_MANIFEST_CONTEXT_FIELDS}  \"rules\": [\n    \"Read proposal-context.json as the source of truth.\",\n    \"Write exactly one musicgraph-proposal/v1 JSON object to proposal.pending.json.\",\n    \"Keep status pending and target equal to the request target.\",\n    \"Do not commit notes directly to any project file.\",\n    \"Preserve sourceGraph* or sourceCatalog* fields when deriving notes from context evidence.\"\n  ],\n  \"schemaVersion\": \"musicgraph-codex-proposal-workflow/v1\"\n}\n")
                add_test(
                    NAME musicgraph_juce_app_load_codex_bundle_proposal_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --bundle-output-dir ${MUSICGRAPH_JUCE_APP_CODEX_LOAD_BUNDLE_DIR}
                        --smoke-load-codex-bundle-proposal
                )
                set(MUSICGRAPH_JUCE_APP_CODEX_STALE_MANIFEST_BUNDLE_DIR "${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_codex_stale_manifest_bundle")
                file(MAKE_DIRECTORY "${MUSICGRAPH_JUCE_APP_CODEX_STALE_MANIFEST_BUNDLE_DIR}")
                configure_file(
                    ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-vst3-audition.pending.json
                    ${MUSICGRAPH_JUCE_APP_CODEX_STALE_MANIFEST_BUNDLE_DIR}/proposal.pending.json
                    COPYONLY
                )
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_STALE_MANIFEST_BUNDLE_DIR}/proposal-context.json" "{\n  \"schemaVersion\": \"musicgraph-proposal-context/v1\",\n  \"catalog\": {}\n}\n")
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_STALE_MANIFEST_BUNDLE_DIR}/workflow.manifest.json" "{\n  \"contextFile\": \"proposal-context.json\",\n  \"expectedProposalFile\": \"proposal.pending.json\",\n  \"promptFile\": \"CODEX_PROMPT.md\",\n  \"request\": {\n    \"instrumentRole\": \"lead\",\n    \"prompt\": \"Audition a short lead proposal through the VST3 smoke fixture.\",\n    \"sectionId\": \"section:a\",\n    \"trackId\": \"track:vst3\"\n  },\n  \"requestId\": \"codex-proposal:section-a:track-vst3:stale-manifest\",\n  \"rules\": [],\n  \"schemaVersion\": \"musicgraph-codex-proposal-workflow/v1\"\n}\n")
                add_test(
                    NAME musicgraph_juce_app_reject_codex_bundle_stale_manifest_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --bundle-output-dir ${MUSICGRAPH_JUCE_APP_CODEX_STALE_MANIFEST_BUNDLE_DIR}
                        --smoke-load-codex-bundle-proposal
                )
                set_tests_properties(musicgraph_juce_app_reject_codex_bundle_stale_manifest_smoke PROPERTIES WILL_FAIL TRUE)
                set(MUSICGRAPH_JUCE_APP_CODEX_BAD_CATALOG_EVIDENCE_BUNDLE_DIR "${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_codex_bad_catalog_evidence_bundle")
                file(MAKE_DIRECTORY "${MUSICGRAPH_JUCE_APP_CODEX_BAD_CATALOG_EVIDENCE_BUNDLE_DIR}")
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_BAD_CATALOG_EVIDENCE_BUNDLE_DIR}/proposal.pending.json" "{\n  \"schemaVersion\": \"musicgraph-proposal/v1\",\n  \"proposalId\": \"proposal:bad-catalog-evidence\",\n  \"status\": \"pending\",\n  \"target\": {\n    \"sectionId\": \"section:a\",\n    \"instrumentRole\": \"lead\",\n    \"trackId\": \"track:vst3\"\n  },\n  \"prompt\": \"Audition a short lead proposal through the VST3 smoke fixture.\",\n  \"notes\": [\n    {\n      \"id\": \"proposal:bad-catalog-evidence:note:1\",\n      \"pitch\": 72,\n      \"velocity\": 96,\n      \"startBeat\": 1.0,\n      \"durationBeats\": 0.25\n    }\n  ],\n  \"catalogEvidence\": [\n    {\n      \"songId\": \"fabricated_catalog_song\",\n      \"sectionPurpose\": \"main_theme\",\n      \"role\": \"lead\",\n      \"reason\": \"not present in the returned bundle context\"\n    }\n  ]\n}\n")
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_BAD_CATALOG_EVIDENCE_BUNDLE_DIR}/proposal-context.json" "{\n  \"schemaVersion\": \"musicgraph-proposal-context/v1\",\n  \"catalog\": {\n    \"detailEvidence\": [\n      {\n        \"songId\": \"mmx_test_fixture\",\n        \"matchingSections\": []\n      }\n    ]\n  }\n}\n")
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_BAD_CATALOG_EVIDENCE_BUNDLE_DIR}/workflow.manifest.json" "{\n  \"contextFile\": \"proposal-context.json\",\n  \"expectedProposalFile\": \"proposal.pending.json\",\n  \"promptFile\": \"CODEX_PROMPT.md\",\n  \"request\": {\n    \"instrumentRole\": \"lead\",\n    \"prompt\": \"Audition a short lead proposal through the VST3 smoke fixture.\",\n    \"sectionId\": \"section:a\",\n    \"trackId\": \"track:vst3\"\n  },\n  \"requestId\": \"codex-proposal:section-a:track-vst3:bad-catalog-evidence\",\n${MUSICGRAPH_JUCE_APP_CODEX_MANIFEST_CONTEXT_FIELDS}  \"rules\": [],\n  \"schemaVersion\": \"musicgraph-codex-proposal-workflow/v1\"\n}\n")
                add_test(
                    NAME musicgraph_juce_app_reject_codex_bundle_bad_catalog_evidence_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --bundle-output-dir ${MUSICGRAPH_JUCE_APP_CODEX_BAD_CATALOG_EVIDENCE_BUNDLE_DIR}
                        --smoke-load-codex-bundle-proposal
                )
                set_tests_properties(musicgraph_juce_app_reject_codex_bundle_bad_catalog_evidence_smoke PROPERTIES WILL_FAIL TRUE)
                set(MUSICGRAPH_JUCE_APP_CODEX_BAD_CATALOG_SOURCE_BUNDLE_DIR "${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_codex_bad_catalog_source_bundle")
                file(MAKE_DIRECTORY "${MUSICGRAPH_JUCE_APP_CODEX_BAD_CATALOG_SOURCE_BUNDLE_DIR}")
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_BAD_CATALOG_SOURCE_BUNDLE_DIR}/proposal.pending.json" "{\n  \"schemaVersion\": \"musicgraph-proposal/v1\",\n  \"proposalId\": \"proposal:bad-catalog-source\",\n  \"status\": \"pending\",\n  \"target\": {\n    \"sectionId\": \"section:a\",\n    \"instrumentRole\": \"lead\",\n    \"trackId\": \"track:vst3\"\n  },\n  \"prompt\": \"Audition a short lead proposal through the VST3 smoke fixture.\",\n  \"notes\": [\n    {\n      \"id\": \"proposal:bad-catalog-source:note:1\",\n      \"pitch\": 72,\n      \"velocity\": 96,\n      \"startBeat\": 1.0,\n      \"durationBeats\": 0.25,\n      \"sourceCatalogPatternId\": \"pattern:missing\",\n      \"sourceCatalogStartTick\": 1920\n    }\n  ]\n}\n")
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_BAD_CATALOG_SOURCE_BUNDLE_DIR}/proposal-context.json" "{\n  \"schemaVersion\": \"musicgraph-proposal-context/v1\",\n  \"catalog\": {\n    \"noteEvidence\": [\n      {\n        \"sourcePatternId\": \"pattern:source:a\",\n        \"notes\": [\n          {\n            \"sourcePatternId\": \"pattern:source:a\",\n            \"sourceStartTick\": 1920\n          }\n        ]\n      }\n    ]\n  }\n}\n")
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_BAD_CATALOG_SOURCE_BUNDLE_DIR}/workflow.manifest.json" "{\n  \"contextFile\": \"proposal-context.json\",\n  \"expectedProposalFile\": \"proposal.pending.json\",\n  \"promptFile\": \"CODEX_PROMPT.md\",\n  \"request\": {\n    \"instrumentRole\": \"lead\",\n    \"prompt\": \"Audition a short lead proposal through the VST3 smoke fixture.\",\n    \"sectionId\": \"section:a\",\n    \"trackId\": \"track:vst3\"\n  },\n  \"requestId\": \"codex-proposal:section-a:track-vst3:bad-catalog-source\",\n${MUSICGRAPH_JUCE_APP_CODEX_MANIFEST_CONTEXT_FIELDS}  \"rules\": [],\n  \"schemaVersion\": \"musicgraph-codex-proposal-workflow/v1\"\n}\n")
                add_test(
                    NAME musicgraph_juce_app_reject_codex_bundle_bad_catalog_source_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --bundle-output-dir ${MUSICGRAPH_JUCE_APP_CODEX_BAD_CATALOG_SOURCE_BUNDLE_DIR}
                        --smoke-load-codex-bundle-proposal
                )
                set_tests_properties(musicgraph_juce_app_reject_codex_bundle_bad_catalog_source_smoke PROPERTIES WILL_FAIL TRUE)
                set(MUSICGRAPH_JUCE_APP_CODEX_BAD_RANGE_BUNDLE_DIR "${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_codex_bad_range_bundle")
                file(MAKE_DIRECTORY "${MUSICGRAPH_JUCE_APP_CODEX_BAD_RANGE_BUNDLE_DIR}")
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_BAD_RANGE_BUNDLE_DIR}/proposal.pending.json" "{\n  \"schemaVersion\": \"musicgraph-proposal/v1\",\n  \"proposalId\": \"proposal:bad-range\",\n  \"status\": \"pending\",\n  \"target\": {\n    \"sectionId\": \"section:a\",\n    \"instrumentRole\": \"lead\",\n    \"trackId\": \"track:vst3\"\n  },\n  \"prompt\": \"Audition a short lead proposal through the VST3 smoke fixture.\",\n  \"notes\": [\n    {\n      \"id\": \"proposal:bad-range:note:1\",\n      \"pitch\": 72,\n      \"velocity\": 96,\n      \"startBeat\": 99.0,\n      \"durationBeats\": 0.25\n    }\n  ]\n}\n")
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_BAD_RANGE_BUNDLE_DIR}/workflow.manifest.json" "{\n  \"contextFile\": \"proposal-context.json\",\n  \"expectedProposalFile\": \"proposal.pending.json\",\n  \"promptFile\": \"CODEX_PROMPT.md\",\n  \"request\": {\n    \"instrumentRole\": \"lead\",\n    \"prompt\": \"Audition a short lead proposal through the VST3 smoke fixture.\",\n    \"sectionId\": \"section:a\",\n    \"trackId\": \"track:vst3\"\n  },\n  \"requestId\": \"codex-proposal:section-a:track-vst3:bad-range\",\n${MUSICGRAPH_JUCE_APP_CODEX_MANIFEST_CONTEXT_FIELDS}  \"rules\": [],\n  \"schemaVersion\": \"musicgraph-codex-proposal-workflow/v1\"\n}\n")
                add_test(
                    NAME musicgraph_juce_app_reject_codex_bundle_bad_range_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --bundle-output-dir ${MUSICGRAPH_JUCE_APP_CODEX_BAD_RANGE_BUNDLE_DIR}
                        --smoke-load-codex-bundle-proposal
                )
                set_tests_properties(musicgraph_juce_app_reject_codex_bundle_bad_range_smoke PROPERTIES WILL_FAIL TRUE)
                add_test(
                    NAME musicgraph_juce_app_reject_startup_bad_range_proposal_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --proposal ${MUSICGRAPH_JUCE_APP_CODEX_BAD_RANGE_BUNDLE_DIR}/proposal.pending.json
                )
                set_tests_properties(musicgraph_juce_app_reject_startup_bad_range_proposal_smoke PROPERTIES WILL_FAIL TRUE)
                set(MUSICGRAPH_JUCE_APP_CODEX_BAD_SOURCE_BUNDLE_DIR "${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_codex_bad_source_bundle")
                file(MAKE_DIRECTORY "${MUSICGRAPH_JUCE_APP_CODEX_BAD_SOURCE_BUNDLE_DIR}")
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_BAD_SOURCE_BUNDLE_DIR}/proposal.pending.json" "{\n  \"schemaVersion\": \"musicgraph-proposal/v1\",\n  \"proposalId\": \"proposal:bad-source\",\n  \"status\": \"pending\",\n  \"target\": {\n    \"sectionId\": \"section:a\",\n    \"instrumentRole\": \"lead\",\n    \"trackId\": \"track:vst3\"\n  },\n  \"prompt\": \"Audition a short lead proposal through the VST3 smoke fixture.\",\n  \"notes\": [\n    {\n      \"id\": \"proposal:bad-source:note:1\",\n      \"pitch\": 72,\n      \"velocity\": 96,\n      \"startBeat\": 1.0,\n      \"durationBeats\": 0.25,\n      \"sourceGraphClipId\": \"clip:missing\",\n      \"sourceGraphNoteId\": \"note:missing\"\n    }\n  ]\n}\n")
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_BAD_SOURCE_BUNDLE_DIR}/workflow.manifest.json" "{\n  \"contextFile\": \"proposal-context.json\",\n  \"expectedProposalFile\": \"proposal.pending.json\",\n  \"promptFile\": \"CODEX_PROMPT.md\",\n  \"request\": {\n    \"instrumentRole\": \"lead\",\n    \"prompt\": \"Audition a short lead proposal through the VST3 smoke fixture.\",\n    \"sectionId\": \"section:a\",\n    \"trackId\": \"track:vst3\"\n  },\n  \"requestId\": \"codex-proposal:section-a:track-vst3:bad-source\",\n${MUSICGRAPH_JUCE_APP_CODEX_MANIFEST_CONTEXT_FIELDS}  \"rules\": [],\n  \"schemaVersion\": \"musicgraph-codex-proposal-workflow/v1\"\n}\n")
                add_test(
                    NAME musicgraph_juce_app_reject_codex_bundle_bad_source_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --bundle-output-dir ${MUSICGRAPH_JUCE_APP_CODEX_BAD_SOURCE_BUNDLE_DIR}
                        --smoke-load-codex-bundle-proposal
                )
                set_tests_properties(musicgraph_juce_app_reject_codex_bundle_bad_source_smoke PROPERTIES WILL_FAIL TRUE)
                set(MUSICGRAPH_JUCE_APP_CODEX_BAD_DIGEST_BUNDLE_DIR "${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_codex_bad_digest_bundle")
                file(MAKE_DIRECTORY "${MUSICGRAPH_JUCE_APP_CODEX_BAD_DIGEST_BUNDLE_DIR}")
                configure_file(
                    ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-vst3-audition.pending.json
                    ${MUSICGRAPH_JUCE_APP_CODEX_BAD_DIGEST_BUNDLE_DIR}/proposal.pending.json
                    COPYONLY
                )
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_BAD_DIGEST_BUNDLE_DIR}/proposal-context.json" "{}\n")
                file(WRITE "${MUSICGRAPH_JUCE_APP_CODEX_BAD_DIGEST_BUNDLE_DIR}/workflow.manifest.json" "{\n  \"contextDigest\": \"0000000000000000000000000000000000000000\",\n  \"contextFile\": \"proposal-context.json\",\n  \"expectedProposalFile\": \"proposal.pending.json\",\n  \"promptFile\": \"CODEX_PROMPT.md\",\n  \"request\": {\n    \"instrumentRole\": \"lead\",\n    \"prompt\": \"Audition a short lead proposal through the VST3 smoke fixture.\",\n    \"sectionId\": \"section:a\",\n    \"trackId\": \"track:vst3\"\n  },\n  \"requestId\": \"codex-proposal:section-a:track-vst3:bad-digest\",\n${MUSICGRAPH_JUCE_APP_CODEX_MANIFEST_CONTEXT_FIELDS}  \"rules\": [],\n  \"schemaVersion\": \"musicgraph-codex-proposal-workflow/v1\"\n}\n")
                add_test(
                    NAME musicgraph_juce_app_reject_codex_bundle_bad_digest_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --bundle-output-dir ${MUSICGRAPH_JUCE_APP_CODEX_BAD_DIGEST_BUNDLE_DIR}
                        --smoke-load-codex-bundle-proposal
                )
                set_tests_properties(musicgraph_juce_app_reject_codex_bundle_bad_digest_smoke PROPERTIES WILL_FAIL TRUE)
                add_test(
                    NAME musicgraph_juce_app_proposal_review_panel_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-vst3-audition.pending.json
                        --smoke-proposal-review-panel
                )
                add_test(
                    NAME musicgraph_juce_app_reject_proposal_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-vst3-audition.pending.json
                        --smoke-reject-proposal
                )
                add_test(
                    NAME musicgraph_juce_app_edit_proposal_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-vst3-audition.pending.json
                        --smoke-edit-first-proposal-note
                )
                add_test(
                    NAME musicgraph_juce_app_partial_accept_proposal_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-vst3-audition.pending.json
                        --smoke-partial-accept-first-proposal-note
                )
                add_test(
                    NAME musicgraph_juce_app_builtin_partial_accept_proposal_snapshot_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-bassline.pending.json
                        --smoke-partial-accept-first-proposal-note
                )
                add_test(
                    NAME musicgraph_juce_app_audition_proposal_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-bassline.pending.json
                        --smoke-audition-proposal-preview
                )
                add_test(
                    NAME musicgraph_juce_app_mute_proposal_note_audition_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-bassline.pending.json
                        --smoke-mute-first-proposal-note
                )
                add_test(
                    NAME musicgraph_juce_app_solo_audition_proposal_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-bassline.pending.json
                        --smoke-solo-audition-first-proposal-note
                )
                add_test(
                    NAME musicgraph_juce_app_vst3_audition_proposal_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-vst3-audition.pending.json
                        --plugin $<TARGET_FILE:musicgraph_test_synth_VST3>
                        --smoke-audition-proposal-preview
                )
                add_test(
                    NAME musicgraph_juce_app_transpose_note_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --smoke-transpose-first-note 12
                )
                add_test(
                    NAME musicgraph_juce_app_move_note_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --smoke-move-first-note
                )
                add_test(
                    NAME musicgraph_juce_app_resize_note_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --smoke-resize-first-note
                )
                add_test(
                    NAME musicgraph_juce_app_piano_roll_drag_edit_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --smoke-piano-roll-drag-edit
                )
                add_test(
                    NAME musicgraph_juce_app_piano_roll_draw_note_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-draw-note
                )
                add_test(
                    NAME musicgraph_juce_app_proposal_piano_roll_drag_edit_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-vst3-audition.pending.json
                        --smoke-proposal-piano-roll-drag-edit
                )
                add_test(
                    NAME musicgraph_juce_app_delete_note_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --smoke-delete-first-note
                )
                add_test(
                    NAME musicgraph_juce_app_select_track_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-select-second-track
                )
                add_test(
                    NAME musicgraph_juce_app_select_section_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-multisection-app-smoke.graph.json
                        --smoke-select-second-section
                )
                add_test(
                    NAME musicgraph_juce_app_export_context_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-select-second-track
                        --smoke-export-proposal-context
                        --context-output ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_proposal_context_smoke.json
                )
                set(MUSICGRAPH_JUCE_APP_PROMPT_OVERRIDE_FILE "${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_prompt_override.txt")
                set(MUSICGRAPH_JUCE_APP_STYLE_OVERRIDE_FILE "${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_style_override.txt")
                file(WRITE "${MUSICGRAPH_JUCE_APP_PROMPT_OVERRIDE_FILE}" "write a counterline for the selected role in the style of {style}\n")
                file(WRITE "${MUSICGRAPH_JUCE_APP_STYLE_OVERRIDE_FILE}" "MMX stage intro\n")
                add_test(
                    NAME musicgraph_juce_app_export_context_prompt_override_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-select-second-track
                        --smoke-export-proposal-context
                        --prompt-file ${MUSICGRAPH_JUCE_APP_PROMPT_OVERRIDE_FILE}
                        --style-file ${MUSICGRAPH_JUCE_APP_STYLE_OVERRIDE_FILE}
                        --context-output ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_proposal_context_prompt_override_smoke.json
                )
                add_test(
                    NAME musicgraph_juce_app_export_codex_bundle_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-select-second-track
                        --smoke-export-codex-bundle
                        --prompt-file ${MUSICGRAPH_JUCE_APP_PROMPT_OVERRIDE_FILE}
                        --style-file ${MUSICGRAPH_JUCE_APP_STYLE_OVERRIDE_FILE}
                        --bundle-output-dir ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_codex_bundle_smoke
                )
                add_test(
                    NAME musicgraph_juce_app_catalog_context_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --catalog ${CMAKE_CURRENT_SOURCE_DIR}/heuristic_exports/index.json
                        --smoke-select-second-track
                        --smoke-load-catalog
                        --smoke-export-proposal-context
                        --context-output ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_catalog_context_smoke.json
                )
                add_test(
                    NAME musicgraph_juce_app_project_save_load_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-save-load-project
                        --project-state ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_project_save_load_smoke.mgd
                )
                add_test(
                    NAME musicgraph_juce_app_new_song_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --new-project-title "New Song Smoke"
                        --smoke-create-new-song
                        --smoke-record-note
                        --smoke-save-load-project
                        --project-state ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_new_song_smoke.mgd
                )
                add_test(
                    NAME musicgraph_juce_app_structure_authoring_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-add-section
                        --smoke-add-role-track
                        --smoke-update-loop
                )
                add_test(
                    NAME musicgraph_juce_app_track_controls_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-track-controls
                )
                add_test(
                    NAME musicgraph_juce_app_section_variation_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-duplicate-section-variation
                )
                add_test(
                    NAME musicgraph_juce_app_tempo_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-update-tempo
                )
                add_test(
                    NAME musicgraph_juce_app_section_purpose_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-update-section-purpose
                )
                add_test(
                    NAME musicgraph_juce_app_loop_policy_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-update-loop-policy
                )
                add_test(
                    NAME musicgraph_juce_app_section_family_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-update-section-family
                )
                add_test(
                    NAME musicgraph_juce_app_variation_family_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-checkpoint.graph.json
                        --smoke-update-variation-family
                )
                add_test(
                    NAME musicgraph_juce_app_pattern_collection_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-checkpoint.graph.json
                        --smoke-update-pattern-collection
                )
                add_test(
                    NAME musicgraph_juce_app_call_response_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-update-call-response-group
                )
                add_test(
                    NAME musicgraph_juce_app_asset_manifest_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-update-asset-manifest
                )
                add_test(
                    NAME musicgraph_juce_app_skeleton_function_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-update-skeleton-function
                )
                add_test(
                    NAME musicgraph_juce_app_grid_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-update-grid
                )
                add_test(
                    NAME musicgraph_juce_app_metronome_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-metronome
                )
                add_test(
                    NAME musicgraph_juce_app_playhead_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-playhead
                )
                add_test(
                    NAME musicgraph_juce_app_midi_export_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-export-midi
                        --midi-output ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_export.mid
                )
                add_test(
                    NAME musicgraph_juce_app_undo_redo_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-undo-redo
                )
                add_test(
                    NAME musicgraph_juce_app_record_note_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-record-note
                )
                add_test(
                    NAME musicgraph_juce_app_select_midi_input_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-select-midi-input
                )
                add_test(
                    NAME musicgraph_juce_app_select_audio_output_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-select-audio-output
                )
                add_test(
                    NAME musicgraph_juce_app_midi_input_bridge_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-midi-input-bridge
                )
                add_test(
                    NAME musicgraph_juce_app_midi_monitor_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-midi-monitor
                )
                add_test(
                    NAME musicgraph_juce_app_vst3_midi_monitor_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --plugin $<TARGET_FILE:musicgraph_test_synth_VST3>
                        --smoke-midi-monitor
                )
                add_test(
                    NAME musicgraph_juce_app_instrument_catalog_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --instrument-catalog ${CMAKE_CURRENT_SOURCE_DIR}/examples/instrument-catalog-smoke.json
                        --smoke-load-instrument-catalog
                        --smoke-assign-instrument
                )
                add_test(
                    NAME musicgraph_juce_app_take_lane_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-create-take-lane
                )
                add_test(
                    NAME musicgraph_juce_app_promote_clip_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-promote-clip
                )
                add_test(
                    NAME musicgraph_juce_app_graph_structure_panel_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-graph-structure-panel
                )
                add_test(
                    NAME musicgraph_juce_app_migrated_corpus_graph_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${MUSICGRAPH_CORPUS_MIGRATION_OUTPUT_DIR}/mmx_flame_mammoth_stage.project.json
                        --smoke-graph-structure-panel
                )
                add_test(
                    NAME musicgraph_juce_app_migrated_corpus_context_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${MUSICGRAPH_CORPUS_MIGRATION_OUTPUT_DIR}/mmx_flame_mammoth_stage.project.json
                        --smoke-export-proposal-context
                        --context-output ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_migrated_corpus_context_smoke.json
                )
                add_test(
                    NAME musicgraph_juce_app_audio_preview_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-preview-audio
                )
                set(MUSICGRAPH_VST3_APP_SMOKE_CATALOG "${CMAKE_CURRENT_BINARY_DIR}/musicgraph_vst3_app_smoke_catalog_$<CONFIG>.json")
                string(CONCAT MUSICGRAPH_VST3_APP_SMOKE_CATALOG_JSON
                    "{\n"
                    "  \"schemaVersion\": \"musicgraph-instrument-catalog/v1\",\n"
                    "  \"sourceRoots\": {\n"
                    "    \"vst3\": [\"$<TARGET_FILE_DIR:musicgraph_test_synth_VST3>\"]\n"
                    "  },\n"
                    "  \"summary\": {\"total\": 3, \"builtin\": 2, \"vst3\": 1, \"sf2\": 0},\n"
                    "  \"instruments\": [\n"
                    "    {\"id\": \"instrument:vst3:test-synth\", \"kind\": \"vst3\", \"name\": \"MusicGraph Test Synth\", \"pluginFormat\": \"VST3\", \"path\": \"$<TARGET_FILE:musicgraph_test_synth_VST3>\", \"available\": true, \"warnings\": []},\n"
                    "    {\"id\": \"instrument:builtin:sine\", \"kind\": \"builtin\", \"name\": \"Built-in Sine\", \"pluginFormat\": \"built_in\", \"available\": true, \"warnings\": []},\n"
                    "    {\"id\": \"instrument:builtin:square\", \"kind\": \"builtin\", \"name\": \"Built-in Square\", \"pluginFormat\": \"built_in\", \"available\": true, \"warnings\": []}\n"
                    "  ]\n"
                    "}\n")
                file(GENERATE OUTPUT "${MUSICGRAPH_VST3_APP_SMOKE_CATALOG}" CONTENT "${MUSICGRAPH_VST3_APP_SMOKE_CATALOG_JSON}")
                if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/FluidR3_GM.sf2")
                    set(MUSICGRAPH_SF2_APP_SMOKE_CATALOG "${CMAKE_CURRENT_BINARY_DIR}/musicgraph_sf2_app_smoke_catalog.json")
                    file(WRITE "${MUSICGRAPH_SF2_APP_SMOKE_CATALOG}" "{\n"
                        "  \"schemaVersion\": \"musicgraph-instrument-catalog/v1\",\n"
                        "  \"sourceRoots\": {\n"
                        "    \"sf2\": [\"${CMAKE_CURRENT_SOURCE_DIR}/assets\"]\n"
                        "  },\n"
                        "  \"summary\": {\"total\": 3, \"builtin\": 2, \"vst3\": 0, \"sf2\": 1},\n"
                        "  \"instruments\": [\n"
                        "    {\"id\": \"instrument:sf2:fluidr3-bass\", \"kind\": \"sf2\", \"name\": \"FluidR3 GM Fingered Bass\", \"pluginFormat\": \"SoundFont2\", \"path\": \"${CMAKE_CURRENT_SOURCE_DIR}/assets/FluidR3_GM.sf2\", \"available\": true, \"sf2PresetCount\": 1, \"sf2Presets\": [{\"name\": \"Fingered Bass\", \"bank\": 0, \"preset\": 33}], \"warnings\": []},\n"
                        "    {\"id\": \"instrument:builtin:sine\", \"kind\": \"builtin\", \"name\": \"Built-in Sine\", \"pluginFormat\": \"built_in\", \"available\": true, \"warnings\": []},\n"
                        "    {\"id\": \"instrument:builtin:square\", \"kind\": \"builtin\", \"name\": \"Built-in Square\", \"pluginFormat\": \"built_in\", \"available\": true, \"warnings\": []}\n"
                        "  ]\n"
                        "}\n")
                    add_test(
                        NAME musicgraph_juce_app_sf2_preview_smoke
                        COMMAND musicgraph_juce_app
                            --smoke
                            --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                            --instrument-catalog ${MUSICGRAPH_SF2_APP_SMOKE_CATALOG}
                            --smoke-sf2-preview-audio
                    )
                    add_test(
                        NAME musicgraph_juce_app_sf2_audition_proposal_smoke
                        COMMAND musicgraph_juce_app
                            --smoke
                            --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                            --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-bassline.pending.json
                            --instrument-catalog ${MUSICGRAPH_SF2_APP_SMOKE_CATALOG}
                            --smoke-assign-sf2-instrument
                            --smoke-audition-proposal-preview
                    )
                    add_test(
                        NAME musicgraph_juce_app_sf2_continuous_loop_playback_smoke
                        COMMAND musicgraph_juce_app
                            --smoke
                            --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                            --instrument-catalog ${MUSICGRAPH_SF2_APP_SMOKE_CATALOG}
                            --smoke-sf2-continuous-loop-playback
                    )
                endif()
                add_test(
                    NAME musicgraph_juce_app_loop_preview_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-loop-preview-audio
                )
                add_test(
                    NAME musicgraph_juce_app_loop_transport_overdub_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-loop-transport-overdub
                )
                add_test(
                    NAME musicgraph_juce_app_section_loop_preview_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-section-loop-preview-audio
                )
                add_test(
                    NAME musicgraph_juce_app_continuous_loop_playback_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --smoke-continuous-loop-playback
                )
                add_test(
                    NAME musicgraph_juce_app_vst3_preview_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --plugin $<TARGET_FILE:musicgraph_test_synth_VST3>
                        --smoke-vst3-preview-audio
                )
                add_test(
                    NAME musicgraph_juce_app_vst3_catalog_preview_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --instrument-catalog ${MUSICGRAPH_VST3_APP_SMOKE_CATALOG}
                        --smoke-assign-vst3-instrument
                        --smoke-vst3-preview-audio
                )
                add_test(
                    NAME musicgraph_juce_app_vst3_catalog_midi_monitor_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --instrument-catalog ${MUSICGRAPH_VST3_APP_SMOKE_CATALOG}
                        --smoke-vst3-catalog-midi-monitor
                )
                add_test(
                    NAME musicgraph_juce_app_vst3_catalog_audition_proposal_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-bassline.pending.json
                        --instrument-catalog ${MUSICGRAPH_VST3_APP_SMOKE_CATALOG}
                        --smoke-assign-vst3-instrument
                        --smoke-audition-proposal-preview
                )
                add_test(
                    NAME musicgraph_juce_app_vst3_loop_preview_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --plugin $<TARGET_FILE:musicgraph_test_synth_VST3>
                        --smoke-vst3-loop-preview-audio
                )
                add_test(
                    NAME musicgraph_juce_app_vst3_catalog_continuous_loop_playback_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-render-smoke.graph.json
                        --instrument-catalog ${MUSICGRAPH_VST3_APP_SMOKE_CATALOG}
                        --smoke-assign-vst3-instrument
                        --smoke-vst3-continuous-loop-playback
                )
                add_test(
                    NAME musicgraph_juce_app_vst3_continuous_loop_playback_smoke
                    COMMAND musicgraph_juce_app
                        --smoke
                        --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                        --plugin $<TARGET_FILE:musicgraph_test_synth_VST3>
                        --smoke-vst3-continuous-loop-playback
                )
            endif()
            set(MUSICGRAPH_VST3_DEVICE_BAD_RANGE_PROPOSAL
                "${CMAKE_CURRENT_BINARY_DIR}/vst3-device-bad-range-proposal.pending.json")
            file(WRITE "${MUSICGRAPH_VST3_DEVICE_BAD_RANGE_PROPOSAL}" "{\n  \"schemaVersion\": \"musicgraph-proposal/v1\",\n  \"proposalId\": \"proposal:vst3-device-bad-range\",\n  \"status\": \"pending\",\n  \"target\": {\n    \"sectionId\": \"section:a\",\n    \"instrumentRole\": \"lead\",\n    \"trackId\": \"track:vst3\"\n  },\n  \"notes\": [\n    {\n      \"id\": \"proposal:vst3-device-bad-range:note:1\",\n      \"pitch\": 72,\n      \"velocity\": 96,\n      \"startBeat\": 99.0,\n      \"durationBeats\": 0.25\n    }\n  ]\n}\n")
            add_test(
                NAME musicgraph_vst3_device_smoke
                COMMAND musicgraph_vst3_device_smoke
                    --plugin $<TARGET_FILE:musicgraph_test_synth_VST3>
                    --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                    --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-vst3-audition.pending.json
                    --loop-section section:a
                    --inject-monitor-note
                    --duration-ms 700
                    --tempo 480
                    --allow-no-audio-device
            )
            add_test(
                NAME musicgraph_vst3_device_accept_proposal_smoke
                COMMAND musicgraph_vst3_device_smoke
                    --plugin $<TARGET_FILE:musicgraph_test_synth_VST3>
                    --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                    --proposal ${CMAKE_CURRENT_SOURCE_DIR}/examples/proposal-vst3-audition.pending.json
                    --accept-proposal
                    --loop-section section:a
                    --duration-ms 700
                    --tempo 480
                    --allow-no-audio-device
            )
            add_test(
                NAME musicgraph_vst3_device_reject_bad_range_proposal_smoke
                COMMAND musicgraph_vst3_device_smoke
                    --plugin $<TARGET_FILE:musicgraph_test_synth_VST3>
                    --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-vst3-render-smoke.graph.json
                    --proposal ${MUSICGRAPH_VST3_DEVICE_BAD_RANGE_PROPOSAL}
                    --loop-section section:a
                    --duration-ms 0
                    --allow-no-audio-device
            )
            set_tests_properties(
                musicgraph_vst3_device_reject_bad_range_proposal_smoke
                PROPERTIES WILL_FAIL TRUE
            )
        endif()
    endif()

    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        if(MUSICGRAPHDAW_BUILD_TOOLS)
            add_test(
                NAME musicgraph_backend_readiness_native_production_artifact_validator
                COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/validate_backend_readiness/validate_backend_readiness.py
                    --verify-input-digests
                    --verify-project-graph
                    --input-root ${CMAKE_CURRENT_SOURCE_DIR}
                    ${MUSICGRAPH_NATIVE_PRODUCTION_READINESS_ARTIFACT}
            )
            set_tests_properties(
                musicgraph_backend_readiness_native_production_artifact_validator
                PROPERTIES DEPENDS musicgraph_backend_readiness_native_production_artifact
            )
        endif()
        add_test(
            NAME musicgraph_python_tool_tests
            COMMAND ${Python3_EXECUTABLE} -m unittest discover -s ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools -p test_*.py
        )
        add_test(
            NAME musicgraph_midi_import_project_artifact
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/import_midi_project/import_midi_project.py
                --demo-smoke
                --output ${MUSICGRAPH_MIDI_IMPORT_PROJECT_ARTIFACT}
        )
        add_test(
            NAME musicgraph_midi_import_project_validator
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/import_midi_project/import_midi_project.py
                --validate
                --project ${MUSICGRAPH_MIDI_IMPORT_PROJECT_ARTIFACT}
        )
        set_tests_properties(
            musicgraph_midi_import_project_validator
            PROPERTIES DEPENDS musicgraph_midi_import_project_artifact
        )
        add_test(
            NAME musicgraph_midi_import_arrangement_projection
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/project_arrangement_projection/project_arrangement_projection.py
                ${MUSICGRAPH_MIDI_IMPORT_PROJECT_ARTIFACT}
                --output ${MUSICGRAPH_MIDI_IMPORT_ARRANGEMENT_PROJECTION_ARTIFACT}
        )
        set_tests_properties(
            musicgraph_midi_import_arrangement_projection
            PROPERTIES DEPENDS musicgraph_midi_import_project_artifact
        )
        add_test(
            NAME musicgraph_midi_import_arrangement_projection_validator
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/project_arrangement_projection/project_arrangement_projection.py
                ${MUSICGRAPH_MIDI_IMPORT_PROJECT_ARTIFACT}
                --validate
                --projection ${MUSICGRAPH_MIDI_IMPORT_ARRANGEMENT_PROJECTION_ARTIFACT}
        )
        set_tests_properties(
            musicgraph_midi_import_arrangement_projection_validator
            PROPERTIES DEPENDS musicgraph_midi_import_arrangement_projection
        )
        if(MUSICGRAPHDAW_ENABLE_JUCE AND MUSICGRAPHDAW_BUILD_APP)
            add_test(
                NAME musicgraph_juce_app_midi_import_graph_smoke
                COMMAND musicgraph_juce_app
                    --smoke
                    --project ${MUSICGRAPH_MIDI_IMPORT_PROJECT_ARTIFACT}
                    --smoke-graph-structure-panel
            )
            set_tests_properties(
                musicgraph_juce_app_midi_import_graph_smoke
                PROPERTIES DEPENDS musicgraph_midi_import_project_artifact
            )
            add_test(
                NAME musicgraph_juce_app_midi_import_context_smoke
                COMMAND musicgraph_juce_app
                    --smoke
                    --project ${MUSICGRAPH_MIDI_IMPORT_PROJECT_ARTIFACT}
                    --smoke-export-proposal-context
                    --context-output ${MUSICGRAPH_JUCE_APP_MIDI_IMPORT_CONTEXT_ARTIFACT}
            )
            set_tests_properties(
                musicgraph_juce_app_midi_import_context_smoke
                PROPERTIES
                    DEPENDS musicgraph_midi_import_project_artifact
                    FIXTURES_SETUP musicgraph_midi_import_context
            )
            add_test(
                NAME musicgraph_juce_app_midi_import_context_validator
                COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/proposal_context_validator/validate_proposal_context.py
                    ${MUSICGRAPH_JUCE_APP_MIDI_IMPORT_CONTEXT_ARTIFACT}
            )
            set_tests_properties(
                musicgraph_juce_app_midi_import_context_validator
                PROPERTIES FIXTURES_REQUIRED musicgraph_midi_import_context
            )
            add_test(
                NAME musicgraph_juce_app_midi_import_save_load_smoke
                COMMAND musicgraph_juce_app
                    --smoke
                    --project ${MUSICGRAPH_MIDI_IMPORT_PROJECT_ARTIFACT}
                    --smoke-save-load-project
                    --project-state ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_midi_import_save_load.mgd
            )
            set_tests_properties(
                musicgraph_juce_app_midi_import_save_load_smoke
                PROPERTIES DEPENDS musicgraph_midi_import_project_artifact
            )
            add_test(
                NAME musicgraph_juce_app_midi_import_export_smoke
                COMMAND musicgraph_juce_app
                    --smoke
                    --project ${MUSICGRAPH_MIDI_IMPORT_PROJECT_ARTIFACT}
                    --smoke-export-midi
                    --midi-output ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_midi_import_export.mid
            )
            set_tests_properties(
                musicgraph_juce_app_midi_import_export_smoke
                PROPERTIES DEPENDS musicgraph_midi_import_project_artifact
            )
        endif()
        add_test(
            NAME musicgraph_arrangement_projection_artifact
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/project_arrangement_projection/project_arrangement_projection.py
                ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-multisection-app-smoke.graph.json
                --output ${MUSICGRAPH_ARRANGEMENT_PROJECTION_ARTIFACT}
        )
        add_test(
            NAME musicgraph_arrangement_projection_artifact_validator
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/project_arrangement_projection/project_arrangement_projection.py
                ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-multisection-app-smoke.graph.json
                --validate
                --projection ${MUSICGRAPH_ARRANGEMENT_PROJECTION_ARTIFACT}
        )
        set_tests_properties(
            musicgraph_arrangement_projection_artifact_validator
            PROPERTIES DEPENDS musicgraph_arrangement_projection_artifact
        )
        add_test(
            NAME musicgraph_sequencer_projection_smoke_report
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/sequencer_projection_smoke/sequencer_projection_smoke.py
                ${MUSICGRAPH_ARRANGEMENT_PROJECTION_ARTIFACT}
                --output ${MUSICGRAPH_SEQUENCER_PROJECTION_SMOKE_REPORT}
        )
        set_tests_properties(
            musicgraph_sequencer_projection_smoke_report
            PROPERTIES DEPENDS musicgraph_arrangement_projection_artifact
        )
        add_test(
            NAME musicgraph_sequencer_projection_smoke_report_validator
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/sequencer_projection_smoke/sequencer_projection_smoke.py
                ${MUSICGRAPH_ARRANGEMENT_PROJECTION_ARTIFACT}
                --validate
                --report ${MUSICGRAPH_SEQUENCER_PROJECTION_SMOKE_REPORT}
        )
        set_tests_properties(
            musicgraph_sequencer_projection_smoke_report_validator
            PROPERTIES DEPENDS musicgraph_sequencer_projection_smoke_report
        )
        add_test(
            NAME musicgraph_sequencer_capture_smoke_report
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/sequencer_capture_smoke/sequencer_capture_smoke.py
                ${MUSICGRAPH_ARRANGEMENT_PROJECTION_ARTIFACT}
                --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-multisection-app-smoke.graph.json
                --output ${MUSICGRAPH_SEQUENCER_CAPTURE_SMOKE_REPORT}
        )
        set_tests_properties(
            musicgraph_sequencer_capture_smoke_report
            PROPERTIES DEPENDS musicgraph_arrangement_projection_artifact
        )
        add_test(
            NAME musicgraph_sequencer_capture_smoke_report_validator
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/sequencer_capture_smoke/sequencer_capture_smoke.py
                ${MUSICGRAPH_ARRANGEMENT_PROJECTION_ARTIFACT}
                --project ${CMAKE_CURRENT_SOURCE_DIR}/examples/project-multisection-app-smoke.graph.json
                --validate
                --report ${MUSICGRAPH_SEQUENCER_CAPTURE_SMOKE_REPORT}
        )
        set_tests_properties(
            musicgraph_sequencer_capture_smoke_report_validator
            PROPERTIES DEPENDS musicgraph_sequencer_capture_smoke_report
        )
        add_test(
            NAME musicgraph_corpus_migration_artifact
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/migrate_catalog_corpus/migrate_catalog_corpus.py
                ${CMAKE_CURRENT_SOURCE_DIR}/heuristic_exports/index.json
                --source-settings-dir ${CMAKE_CURRENT_SOURCE_DIR}/user_settings
                --output-dir ${MUSICGRAPH_CORPUS_MIGRATION_OUTPUT_DIR}
                --output-manifest ${MUSICGRAPH_CORPUS_MIGRATION_MANIFEST}
        )
        set_tests_properties(
            musicgraph_corpus_migration_artifact
            PROPERTIES FIXTURES_SETUP musicgraph_corpus_migration
        )
        add_test(
            NAME musicgraph_corpus_migration_artifact_validator
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/validate_corpus_migration/validate_corpus_migration.py
                --verify-output-projects
                ${MUSICGRAPH_CORPUS_MIGRATION_MANIFEST}
        )
        set_tests_properties(
            musicgraph_corpus_migration_artifact_validator
            PROPERTIES FIXTURES_REQUIRED musicgraph_corpus_migration
        )
        add_test(
            NAME musicgraph_corpus_arrangement_projection_artifact
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/project_arrangement_projection/project_arrangement_projection.py
                --corpus-manifest ${MUSICGRAPH_CORPUS_MIGRATION_MANIFEST}
                --output-dir ${MUSICGRAPH_CORPUS_ARRANGEMENT_PROJECTION_OUTPUT_DIR}
                --output-manifest ${MUSICGRAPH_CORPUS_ARRANGEMENT_PROJECTION_MANIFEST}
        )
        set_tests_properties(
            musicgraph_corpus_arrangement_projection_artifact
            PROPERTIES
                FIXTURES_REQUIRED musicgraph_corpus_migration
                FIXTURES_SETUP musicgraph_corpus_arrangement_projection
        )
        add_test(
            NAME musicgraph_corpus_arrangement_projection_artifact_validator
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/project_arrangement_projection/project_arrangement_projection.py
                --corpus-manifest ${MUSICGRAPH_CORPUS_ARRANGEMENT_PROJECTION_MANIFEST}
                --validate-corpus
                --verify-output-projections
        )
        set_tests_properties(
            musicgraph_corpus_arrangement_projection_artifact_validator
            PROPERTIES FIXTURES_REQUIRED musicgraph_corpus_arrangement_projection
        )
        add_test(
            NAME musicgraph_corpus_sequencer_projection_smoke_report
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/sequencer_projection_smoke/sequencer_projection_smoke.py
                --corpus-manifest ${MUSICGRAPH_CORPUS_ARRANGEMENT_PROJECTION_MANIFEST}
                --output-dir ${MUSICGRAPH_CORPUS_SEQUENCER_PROJECTION_SMOKE_OUTPUT_DIR}
                --output-manifest ${MUSICGRAPH_CORPUS_SEQUENCER_PROJECTION_SMOKE_MANIFEST}
        )
        set_tests_properties(
            musicgraph_corpus_sequencer_projection_smoke_report
            PROPERTIES
                FIXTURES_REQUIRED musicgraph_corpus_arrangement_projection
                FIXTURES_SETUP musicgraph_corpus_sequencer_projection_smoke
        )
        add_test(
            NAME musicgraph_corpus_sequencer_projection_smoke_report_validator
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/sequencer_projection_smoke/sequencer_projection_smoke.py
                --corpus-manifest ${MUSICGRAPH_CORPUS_SEQUENCER_PROJECTION_SMOKE_MANIFEST}
                --validate-corpus
                --verify-output-reports
        )
        set_tests_properties(
            musicgraph_corpus_sequencer_projection_smoke_report_validator
            PROPERTIES FIXTURES_REQUIRED musicgraph_corpus_sequencer_projection_smoke
        )
        add_test(
            NAME musicgraph_corpus_sequencer_capture_smoke_report
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/sequencer_capture_smoke/sequencer_capture_smoke.py
                --corpus-manifest ${MUSICGRAPH_CORPUS_ARRANGEMENT_PROJECTION_MANIFEST}
                --output-dir ${MUSICGRAPH_CORPUS_SEQUENCER_CAPTURE_SMOKE_OUTPUT_DIR}
                --output-manifest ${MUSICGRAPH_CORPUS_SEQUENCER_CAPTURE_SMOKE_MANIFEST}
        )
        set_tests_properties(
            musicgraph_corpus_sequencer_capture_smoke_report
            PROPERTIES
                FIXTURES_REQUIRED musicgraph_corpus_arrangement_projection
                FIXTURES_SETUP musicgraph_corpus_sequencer_capture_smoke
        )
        add_test(
            NAME musicgraph_corpus_sequencer_capture_smoke_report_validator
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/sequencer_capture_smoke/sequencer_capture_smoke.py
                --corpus-manifest ${MUSICGRAPH_CORPUS_SEQUENCER_CAPTURE_SMOKE_MANIFEST}
                --validate-corpus
                --verify-output-reports
        )
        set_tests_properties(
            musicgraph_corpus_sequencer_capture_smoke_report_validator
            PROPERTIES FIXTURES_REQUIRED musicgraph_corpus_sequencer_capture_smoke
        )
        if(MUSICGRAPHDAW_ENABLE_JUCE AND MUSICGRAPHDAW_BUILD_TOOLS)
            set_tests_properties(
                musicgraph_juce_app_migrated_corpus_graph_smoke
                PROPERTIES FIXTURES_REQUIRED musicgraph_corpus_migration
            )
            set_tests_properties(
                musicgraph_juce_app_migrated_corpus_context_smoke
                PROPERTIES
                    FIXTURES_REQUIRED musicgraph_corpus_migration
                    FIXTURES_SETUP musicgraph_migrated_corpus_context
                    DEPENDS musicgraph_corpus_migration_artifact
            )
            add_test(
                NAME musicgraph_juce_app_migrated_corpus_context_validator
                COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/proposal_context_validator/validate_proposal_context.py
                    ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_migrated_corpus_context_smoke.json
            )
            set_tests_properties(
                musicgraph_juce_app_migrated_corpus_context_validator
                PROPERTIES FIXTURES_REQUIRED "musicgraph_corpus_migration;musicgraph_migrated_corpus_context"
            )
            add_test(
                NAME musicgraph_juce_app_migrated_corpus_codex_prepare
                COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/codex_proposal_workflow/codex_proposal_workflow.py
                    prepare
                    ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_migrated_corpus_context_smoke.json
                    --out-dir ${MUSICGRAPH_MIGRATED_CORPUS_CODEX_BUNDLE_DIR}
                    --overwrite
            )
            set_tests_properties(
                musicgraph_juce_app_migrated_corpus_codex_prepare
                PROPERTIES
                    FIXTURES_REQUIRED musicgraph_migrated_corpus_context
                    FIXTURES_SETUP musicgraph_migrated_corpus_codex_bundle
            )
            add_test(
                NAME musicgraph_juce_app_migrated_corpus_proposal_service
                COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/proposal_service/generate_proposal.py
                    ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_migrated_corpus_context_smoke.json
                    --output ${MUSICGRAPH_MIGRATED_CORPUS_CODEX_BUNDLE_DIR}/proposal.pending.json
            )
            set_tests_properties(
                musicgraph_juce_app_migrated_corpus_proposal_service
                PROPERTIES
                    FIXTURES_REQUIRED musicgraph_migrated_corpus_codex_bundle
                    FIXTURES_SETUP musicgraph_migrated_corpus_pending_proposal
            )
            add_test(
                NAME musicgraph_juce_app_migrated_corpus_codex_check
                COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/codex_proposal_workflow/codex_proposal_workflow.py
                    check
                    ${MUSICGRAPH_MIGRATED_CORPUS_CODEX_BUNDLE_DIR}
            )
            set_tests_properties(
                musicgraph_juce_app_migrated_corpus_codex_check
                PROPERTIES
                    FIXTURES_REQUIRED musicgraph_migrated_corpus_pending_proposal
                    FIXTURES_SETUP musicgraph_migrated_corpus_checked_proposal
            )
            add_test(
                NAME musicgraph_juce_app_migrated_corpus_load_codex_bundle_smoke
                COMMAND musicgraph_juce_app
                    --smoke
                    --project ${MUSICGRAPH_CORPUS_MIGRATION_OUTPUT_DIR}/mmx_flame_mammoth_stage.project.json
                    --bundle-output-dir ${MUSICGRAPH_MIGRATED_CORPUS_CODEX_BUNDLE_DIR}
                    --smoke-load-codex-bundle-proposal
            )
            set_tests_properties(
                musicgraph_juce_app_migrated_corpus_load_codex_bundle_smoke
                PROPERTIES FIXTURES_REQUIRED "musicgraph_corpus_migration;musicgraph_migrated_corpus_checked_proposal"
            )
            add_test(
                NAME musicgraph_juce_app_migrated_corpus_accept_codex_bundle_smoke
                COMMAND musicgraph_juce_app
                    --smoke
                    --project ${MUSICGRAPH_CORPUS_MIGRATION_OUTPUT_DIR}/mmx_flame_mammoth_stage.project.json
                    --bundle-output-dir ${MUSICGRAPH_MIGRATED_CORPUS_CODEX_BUNDLE_DIR}
                    --smoke-load-codex-bundle-proposal
                    --smoke-accept-proposal
            )
            set_tests_properties(
                musicgraph_juce_app_migrated_corpus_accept_codex_bundle_smoke
                PROPERTIES FIXTURES_REQUIRED "musicgraph_corpus_migration;musicgraph_migrated_corpus_checked_proposal"
            )
            add_test(
                NAME musicgraph_juce_app_migrated_corpus_accept_save_load_smoke
                COMMAND musicgraph_juce_app
                    --smoke
                    --project ${MUSICGRAPH_CORPUS_MIGRATION_OUTPUT_DIR}/mmx_flame_mammoth_stage.project.json
                    --bundle-output-dir ${MUSICGRAPH_MIGRATED_CORPUS_CODEX_BUNDLE_DIR}
                    --smoke-load-codex-bundle-proposal
                    --smoke-accept-proposal
                    --smoke-save-load-accepted-proposal
                    --project-state ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_migrated_corpus_accept_save_load.mgd
            )
            set_tests_properties(
                musicgraph_juce_app_migrated_corpus_accept_save_load_smoke
                PROPERTIES FIXTURES_REQUIRED "musicgraph_corpus_migration;musicgraph_migrated_corpus_checked_proposal"
            )
            add_test(
                NAME musicgraph_juce_app_migrated_corpus_accept_midi_export_smoke
                COMMAND musicgraph_juce_app
                    --smoke
                    --project ${MUSICGRAPH_CORPUS_MIGRATION_OUTPUT_DIR}/mmx_flame_mammoth_stage.project.json
                    --bundle-output-dir ${MUSICGRAPH_MIGRATED_CORPUS_CODEX_BUNDLE_DIR}
                    --smoke-load-codex-bundle-proposal
                    --smoke-accept-proposal
                    --smoke-export-accepted-proposal-midi
                    --midi-output ${CMAKE_CURRENT_BINARY_DIR}/musicgraph_juce_app_migrated_corpus_accept.mid
            )
            set_tests_properties(
                musicgraph_juce_app_migrated_corpus_accept_midi_export_smoke
                PROPERTIES FIXTURES_REQUIRED "musicgraph_corpus_migration;musicgraph_migrated_corpus_checked_proposal"
            )
        endif()
    else()
        message(STATUS "Skipping Python tool tests: Python3 interpreter was not found.")
    endif()
endif()

if(MUSICGRAPHDAW_BUILD_APP)
    if(WIN32)
        add_executable(musicgraph_app WIN32
            src/app/win32_main.cpp
        )
        target_link_libraries(musicgraph_app PRIVATE
            musicgraph_domain
            user32
            gdi32
            dwmapi
            winmm
        )
        target_compile_definitions(musicgraph_app PRIVATE
            UNICODE
            _UNICODE
            NOMINMAX
            WIN32_LEAN_AND_MEAN
        )
    else()
        message(STATUS "Skipping native app shell: MUSICGRAPHDAW_BUILD_APP is ON but this is not a Windows build.")
    endif()
endif()
