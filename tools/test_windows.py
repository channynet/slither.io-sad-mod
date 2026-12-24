from build_windows import ROOT, BIN, BUILD, run
import subprocess
import sys
import tempfile
BUILD.mkdir(parents=True, exist_ok=True)
subprocess.run([sys.executable, str(ROOT / 'tools/test_font_coverage.py')], check=True)
subprocess.run([sys.executable, str(ROOT / 'tools/test_no_mod.py')], check=True)
subprocess.run([sys.executable, str(ROOT / 'tools/test_kill_star_record.py')], check=True)
subprocess.run([sys.executable, str(ROOT / 'tools/test_auto_update.py')], check=True)
subprocess.run([sys.executable, str(ROOT / 'tools/test_server_tls.py')], check=True)
test = BUILD / 'ntl_protocol_test.exe'
run([BIN / 'x86_64-w64-mingw32-clang.exe', '-std=gnu11', '-O1', '-static',
     ROOT / 'tests/ntl_protocol_test.c', ROOT / 'app/src/network/ntl_protocol.c',
     ROOT / 'app/src/external/mongoose.c', '-lws2_32', '-o', test])
print(run([test]))
prefs_test = BUILD / 'native_preferences_test.exe'
flags = ['-DGLFW_INCLUDE_NONE','-DGLFW_INCLUDE_VULKAN','-DSETTINGS_VERSION="1.3"']
for folder in ['glfw/include','thermite/include','thermite/src','.tools/Vulkan-Headers/include']:
    flags += ['-I',str(ROOT / folder)]
run([BIN / 'x86_64-w64-mingw32-clang.exe','-std=gnu11','-O1','-static',*flags,
     ROOT / 'tests/native_preferences_test.c', ROOT / 'app/src/game/native_preferences.c',
     ROOT / 'app/src/game/user_settings.c', ROOT / 'app/src/game/replay_appearance.c', ROOT / 'app/src/external/mongoose.c',
     '-ffunction-sections','-fdata-sections','-Wl,--gc-sections',
     '-lws2_32','-o',prefs_test])
with tempfile.TemporaryDirectory(prefix='preferences-test-', dir=BUILD) as sandbox:
    result = subprocess.run([str(prefs_test)],cwd=sandbox,check=True,capture_output=True,text=True,encoding="utf-8",errors="replace")
    print(result.stdout)

for name, sources, extra in [
    ('food_appearance', ['app/src/rendering/fd_renderer.c'], [*flags,'-ffunction-sections','-fdata-sections','-Wl,--gc-sections']),
    ('battle_border', [], []),
    ('replay_pose', [], []),
    ('menu_background', ['thermite/src/external/stb/stb_image.c','thermite/src/external/stb/stb_image_write.c'], [*flags,'-DCIMGUI_NO_EXPORT','-ffunction-sections','-fdata-sections','-Wl,--gc-sections']),
    ('skin_wire', [], []),
    ('snake_swarm', ['app/src/game/snake_swarm.c'], [*flags,'-DCIMGUI_NO_EXPORT','-ffunction-sections','-fdata-sections','-Wl,--gc-sections']),
    ('skin_generator', ['app/src/game/skin_generator.c','app/src/external/quickjs-ng/quickjs-amalgam.c'], []),
    ('skin_library', ['app/src/game/skin_library.c','app/src/external/mongoose.c'], ['-lws2_32']),
    ('window_startup', ['thermite/src/core/tentry.c'], [*flags]),
    ('gradient_skin', ['app/src/ui/skin_gradient.c','app/src/ui/fire_skin.c'], [*flags,'-DCIMGUI_NO_EXPORT','-ffunction-sections','-fdata-sections','-Wl,--gc-sections']),
    ('target_identity', [], []),
    ('ping_tracker', [], ['-D_WIN32_WINNT=0x0A00','-lws2_32']),
    ('team_status', ['app/src/network/ntl_protocol.c','app/src/external/mongoose.c'], ['-lws2_32']),
    ('bot_steering', ['app/src/game/input.c','app/src/game/body_hug_worker.c'], [*flags,'-DCIMGUI_NO_EXPORT','-ffunction-sections','-fdata-sections','-Wl,--gc-sections']),
    ('sbot_integration', ['app/src/game/sbot.c','app/src/game/defensive_planner.c','app/src/game/body_loop.c','thermite/src/util/tdarray.c'], [*flags,'-DCIMGUI_NO_EXPORT']),
    ('sbot_live_loop', ['app/src/game/sbot.c','app/src/game/defensive_planner.c','app/src/game/body_loop.c','thermite/src/util/tdarray.c'], [*flags,'-DCIMGUI_NO_EXPORT']),
    ('sbot_size_hold', ['app/src/game/sbot.c','app/src/game/defensive_planner.c','app/src/game/body_loop.c','thermite/src/util/tdarray.c'], [*flags,'-DCIMGUI_NO_EXPORT']),
    ('sbot_body_join', ['app/src/game/sbot.c','app/src/game/defensive_planner.c','app/src/game/body_loop.c','thermite/src/util/tdarray.c'], [*flags,'-DCIMGUI_NO_EXPORT']),
    ('defensive_planner', ['app/src/game/defensive_planner.c','app/src/game/body_loop.c'], []),
    ('credential_store', ['app/src/network/credential_store.c'], ['-lcrypt32']),
    ('cosmetic_geometry', [], []),
    ('body_loop', ['app/src/game/body_loop.c','app/src/game/defensive_planner.c'], []),
    ('body_follow_recovery', ['app/src/game/body_loop.c','app/src/game/defensive_planner.c'], []),
    ('body_outward_guard', ['app/src/game/body_loop.c','app/src/game/defensive_planner.c'], []),
    ('tag_attachment', [], []),
    ('image_library', ['app/src/ui/image_library.c','app/src/external/mongoose.c'], ['-lws2_32']),
    ('head_point_geometry', [], []),
    ('input_timing', [], []),
    ('position_correction', ['app/src/game/oef.c','thermite/src/util/tdarray.c'], [*flags,'-DCIMGUI_NO_EXPORT']),
    ('server_status', ['app/src/network/server_status.c','app/src/network/server_history.c','app/src/network/server_address.c','app/src/external/mongoose.c'], ['-lws2_32']),
    ('server_population', ['app/src/network/server_status.c','app/src/network/server_history.c','app/src/network/server_address.c','app/src/external/mongoose.c'], ['-lws2_32']),
    ('server_catalog', ['app/src/external/mongoose.c','app/src/network/server_history.c'], ['-lws2_32']),
    ('server_labels', ['app/src/external/mongoose.c'], ['-lws2_32']),
    ('client_access', ['app/src/external/mongoose.c'], ['-lws2_32']),
    ('user_settings_file', ['app/src/game/user_settings.c','app/src/game/native_preferences.c','app/src/game/replay_appearance.c','app/src/external/mongoose.c'], [*flags,'-lws2_32','-ffunction-sections','-fdata-sections','-Wl,--gc-sections']),
    ('server_address', ['app/src/network/server_address.c','app/src/external/mongoose.c'], ['-lws2_32']),
    ('server_history', ['app/src/network/server_history.c'], []),
    ('duel_record', [], []),
    ('ntl_bot_core', ['app/src/game/ntl_bot_core.c'], []),
    ('path_choice', [], []),
    ('frame_pacer', [], []),
    ('safe_wall', [], []),
    ('fire_skin', ['app/src/ui/fire_skin.c'], [*flags,'-DCIMGUI_NO_EXPORT']),
    ('team_minimap', [], []),
    ('gameplay_review', ['thermite/src/util/tdarray.c','app/src/network/ntl_protocol.c','app/src/external/mongoose.c'], ['-lws2_32',*flags,'-DCIMGUI_NO_EXPORT','-ffunction-sections','-fdata-sections','-Wl,--gc-sections']),
    ('network_pump', ['app/src/external/mongoose.c'], ['-D_WIN32_WINNT=0x0A00','-lws2_32']),
    ('transport_isolation', ['app/src/external/mongoose.c'], ['-D_WIN32_WINNT=0x0A00','-lws2_32']),
    ('link_probe_policy', [], ['-lws2_32','-liphlpapi','-lwlanapi']),
    ('present_policy', [], ['-I',str(ROOT / '.tools/Vulkan-Headers/include')]),
    ('frame_acquire', ['thermite/src/graphics/tframe_acquire.c'], [*flags,'-ffunction-sections','-fdata-sections','-Wl,--gc-sections']),
    ('perf_trace', ['app/src/game/perf_trace.c'], ['-lpdh']),
    ('minimap_update', [], ['-O2']),
    ('team_membership', [], []),
    ('name_layout', [], []),
    ('minimap_upload', ['app/src/rendering/mm_renderer.c'], [*flags,'-ffunction-sections','-fdata-sections','-Wl,--gc-sections']),
    ('window_refresh', ['thermite/src/framework/twindow.c'], [*flags,'-ffunction-sections','-fdata-sections','-Wl,--gc-sections']),
    ('tag_image', ['app/src/ui/tag_image.c','thermite/src/external/stb/stb_image.c'], ['-I',str(ROOT / 'thermite/src')]),
    ('wall_status', [], []),
    ('body_hug', [], []),
    ('ntl_tags', ['app/src/game/ntl_tags.c'], []),
    ('tag_share', ['app/src/network/tag_share_proto.c','app/src/external/mongoose.c'], ['-lws2_32']),
    ('tag_share_worker', ['app/src/network/tag_share_proto.c','app/src/external/mongoose.c'], [*flags,'-DCIMGUI_NO_EXPORT','-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-lws2_32']),
    ('picture_worker', ['app/src/ui/picture_worker.c','app/src/ui/tag_image.c','thermite/src/external/stb/stb_image.c'], ['-I',str(ROOT / 'thermite/src')]),
    ('screenshot_png', ['thermite/src/external/stb/stb_image_write.c','thermite/src/external/stb/stb_image.c'], ['-I',str(ROOT / 'thermite/src')]),
]:
    executable = BUILD / f'{name}_test.exe'
    compile_command=[BIN / 'x86_64-w64-mingw32-clang.exe','-std=gnu11','-O1','-static',
         ROOT / f'tests/{name}_test.c',*[ROOT / s for s in sources],*extra,'-o',executable]
    run(compile_command)
    with tempfile.TemporaryDirectory(prefix=f'{name}-test-',dir=BUILD) as sandbox:
        args = [str(executable)]
        if name == 'tag_image': args.append(str(ROOT / 'app/res/personal/black-wings.png'))
        if name == 'ntl_tags': args.append(str(ROOT / 'app/res/ntl-tags/tags.txt'))
        if name == 'picture_worker': args.append(str(ROOT / 'app/res/ntl-tags/t5.png'))
        result = subprocess.run(args,cwd=sandbox,check=True,capture_output=True,text=True,encoding="utf-8",errors="replace")
        print(result.stdout)
        if name == 'network_pump':
            # Exercise the supported unknown-telemetry path on every Windows run.
            fallback = BUILD / 'network_pump_no_tcp_info_test.exe'
            run([*compile_command[:-2], '-DNTDDI_VERSION=0', '-o', fallback])
            result = subprocess.run([str(fallback)],cwd=sandbox,check=True,capture_output=True,text=True,encoding='utf-8',errors='replace')
            print(result.stdout)

subprocess.run([sys.executable, str(ROOT / 'tools/test_korean_input.py')], check=True)
http_test = BUILD / 'http_simple_test.exe'
run([BIN / 'x86_64-w64-mingw32-clang.exe','-std=gnu11','-O1','-static',
     ROOT / 'tests/http_simple_test.c','-lwinhttp','-o',http_test])
subprocess.run([sys.executable, str(ROOT / 'tools/test_http_simple.py'), str(http_test)], check=True)
