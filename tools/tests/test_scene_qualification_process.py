"""Connected CPU coverage/result qualification; actual GPU runs remain explicit."""
from pathlib import Path
import argparse
import copy
import json
import re
import shutil
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import scene_runner
import validate_contract
from process_runner import run_process

ROOT = scene_runner.ROOT
# Independently reviewed against public services and the native FeatureWorld
# callbacks. New surfaces must extend their actual exercises and this inventory.
SCENE_SURFACES = {
    'component.name', 'component.transform', 'component.camera', 'component.mesh-renderer',
    'authoring.camera.set', 'authoring.mesh-renderer.set', 'tools.scene-runner.catalog',
    'tools.scene-runner.run', 'tools.scene-runner.results',
    'authoring.mutation.status', 'authoring.mutation.execute', 'authoring.mutation.query',
    'authoring.entity.create', 'authoring.entity.delete', 'authoring.entity.reparent',
    'authoring.name.set', 'authoring.transform.set', 'authoring.batch.preview',
    'authoring.batch.execute', 'authoring.history.inspect', 'authoring.history.undo',
    'authoring.history.redo', 'authoring.history.clear',
    'asset.metadata.read', 'asset.metadata.write', 'asset.catalog.refresh',
    'asset.catalog.query', 'asset.catalog.resolve',
    'asset.importers', 'asset.import.prepare', 'asset.import.publish', 'asset.cache.query',
    'asset.cache.read', 'asset.cache.usage', 'asset.cache.reload', 'asset.cache.prune',
    'asset.cache.clear', 'asset.cache.recover',
    'asset.jobs.submit', 'asset.jobs.query', 'asset.jobs.cancel', 'asset.jobs.drain',
    'asset.jobs.take', 'asset.jobs.close',
    'asset.gltf.inspect', 'asset.gltf.convert', 'asset.gltf.textures',
    'asset.gltf.materials', 'asset.gltf.asset.convert', 'asset.gltf.asset.encode', 'asset.gltf.asset.decode',
    'content.mesh.prepare', 'content.scene.prepare', 'content.gltf-scene.prepare',
    'scene.render.extract', 'content.client-export',
}
PLAY_SURFACES = {'physics.authoring-preview', 'terminal.scene.physics'}
SCENE_CASES = {
    'component.rigid-body': 'featureworld.rigid-bodies',
    'command.set-rigid-body': 'featureworld.rigid-bodies',
    'component.script': 'featureworld.components',
    'command.set-script': 'featureworld.components',
    'component.audio-source': 'featureworld.components',
    'component.audio-listener': 'featureworld.components',
    'command.set-audio-source': 'featureworld.components',
    'command.set-audio-listener': 'featureworld.components',
    'content.prefab.prepare': 'featureworld.prefab-instances',
    'authoring.instantiate-prefab': 'featureworld.prefab-instances',
    'tools.prefab-authoring': 'featureworld.prefab-workflows',
    'terminal.scene.physics': 'featureworld.play-lifecycle',
    'input.actions.inject': 'featureworld.input-actions',
}
SCENE_SURFACES.update(SCENE_CASES)
LUA_CASES = {
    **dict.fromkeys((
        'lua.audio.play', 'lua.audio.pause', 'lua.audio.resume', 'lua.audio.stop',
        'lua.audio.set-volume', 'lua.audio.set-looping',
        'lua.api-version', 'lua.entity.name', 'lua.entity.position', 'lua.entity.camera-near',
        'lua.entity.set-name', 'lua.time.tick', 'lua.time.delta', 'lua.log.info', 'lua.math.clamp',
    ), 'featureworld.components'),
    **dict.fromkeys((
        'lua.physics.velocity', 'lua.physics.set-velocity', 'lua.physics.force', 'lua.physics.impulse',
        'lua.physics.teleport', 'lua.physics.kinematic-target', 'lua.physics.raycast',
        'lua.physics.overlap-sphere', 'lua.physics.overlap-box', 'lua.physics.remove-body',
        'lua.physics.create-body',
    ), 'featureworld.rigid-bodies'),
    'lua.prefab.spawn': 'featureworld.script-spawning',
    'lua.entity.destroy': 'featureworld.script-spawning',
    'lua.hud.show': 'featureworld.play-lifecycle',
    'lua.input.action': 'featureworld.input-actions',
}
GAMEPLAY_SURFACES = {
    'storage.runtime.inventory.take-fenced': 'shark.wayfarer.hud',
    'server.regions.inventory.take-fenced': 'shark.wayfarer.hud',
    'wayfarer.hud.pump': 'shark.wayfarer.hud',
    'wayfarer.hud.render': 'shark.wayfarer.hud-layout',
    'wayfarer.quest-view.encode': 'shark.wayfarer.hud',
    'wayfarer.quest-view.decode': 'shark.wayfarer.hud',
    'wayfarer.quest-view.publish': 'shark.wayfarer.hud',
    'wayfarer.hud.create': 'shark.wayfarer.hud',
    'wayfarer.hud.refresh': 'shark.wayfarer.hud',
    'wayfarer.hud.select': 'shark.wayfarer.hud',
    'wayfarer.hud.pending': 'shark.wayfarer.hud',
    'wayfarer.hud.receive_quests': 'shark.wayfarer.hud',
    'wayfarer.hud.recover': 'shark.wayfarer.hud',
    'wayfarer.hud.snapshot': 'shark.wayfarer.hud',
    'wayfarer.party.shared_revision': 'shark.wayfarer.social',
    'wayfarer.party.forget': 'shark.wayfarer.social',
    'wayfarer.chat.send': 'shark.wayfarer.social',
    'wayfarer.chat.take': 'shark.wayfarer.social',
    'wayfarer.party.create': 'shark.wayfarer.social',
    'wayfarer.party.invite': 'shark.wayfarer.social',
    'wayfarer.party.accept': 'shark.wayfarer.social',
    'wayfarer.party.leave': 'shark.wayfarer.social',
    'wayfarer.party.view': 'shark.wayfarer.social',
    'wayfarer.party.same_party': 'shark.wayfarer.social',
    'wayfarer.trade.open': 'shark.wayfarer.trade',
    'wayfarer.trade.offer': 'shark.wayfarer.trade',
    'wayfarer.trade.confirm': 'shark.wayfarer.trade',
    'wayfarer.trade.cancel': 'shark.wayfarer.trade',
    'wayfarer.trade.take': 'shark.wayfarer.trade',
    'server.regions.npc.events': 'shark.wayfarer.quests',
    'wayfarer.quest.accept': 'shark.wayfarer.quests',
    'wayfarer.quest.credit': 'shark.wayfarer.quests',
    'wayfarer.quest.claim': 'shark.wayfarer.quests',
    'wayfarer.inventory.inspect': 'shark.wayfarer.inventory',
    'wayfarer.inventory.grant': 'shark.wayfarer.inventory',
    'wayfarer.inventory.split': 'shark.wayfarer.inventory',
    'wayfarer.inventory.merge': 'shark.wayfarer.inventory',
    'wayfarer.inventory.equip': 'shark.wayfarer.equipment',
    'wayfarer.inventory.unequip': 'shark.wayfarer.equipment',
    'wayfarer.equipment.publish': 'shark.wayfarer.equipment',
    'wayfarer.equipment.apply': 'shark.wayfarer.equipment',
    'wayfarer.roster': 'shark.wayfarer.entry',
    'wayfarer.enter': 'shark.wayfarer.entry',
    'server.combat.reconnect': 'shark.server.gameplay-lifecycle',
    'server.combat.active-entities': 'shark.server.gameplay-lifecycle',
    'net.combat.client': 'shark.core.combat-client',
    'script.contacts.owned-dispatch': 'shark.core.script-runtime',
    'script.entity.host-lifecycle': 'shark.core.script-runtime',
    'server.combat.submit': 'shark.server.combat',
    'combat.rules.evaluate': 'shark.core.combat-rules',
    'net.movement.prediction': 'shark.core.movement-prediction',
    'net.replica.presentation': 'shark.core.net-interpolation',
    'server.movement.submit': 'shark.server.movement',
}
GPU_SURFACES = {'tools.scene-runner.gpu', 'graphics.scene.render', 'terminal.scene.capture',
                'graphics.prefab-lifetimes'}
EXPORT_SURFACES = {'content.client-export.package'}
TERMINAL_SURFACES = {
    'terminal.protocol.discover', 'terminal.schema.components', 'terminal.project.open',
    'terminal.project.status', 'terminal.project.close', 'terminal.scene.query',
    'terminal.scene.inspect', 'terminal.scene.continue',
    'terminal.wayfarer.read', 'terminal.wayfarer.validate', 'terminal.wayfarer.write',
    'terminal.scene.cell.prepare', 'terminal.scene.cell.export', 'terminal.cell.inspect',
}
TERMINAL_EDITING_SURFACES = {
    'terminal.project.create', 'terminal.scene.preview', 'terminal.scene.mutate',
    'terminal.scene.history', 'terminal.scene.mutation_status', 'terminal.scene.mutation_outcome',
    'terminal.scene.save', 'terminal.scene.reload', 'terminal.text.read', 'terminal.text.write',
    'terminal.text.release',
}
TERMINAL_SURFACES |= TERMINAL_EDITING_SURFACES
TERMINAL_IMPORT_SURFACES = {
    'terminal.asset.importers', 'terminal.asset.metadata.read', 'terminal.asset.metadata.write',
    'terminal.asset.metadata.release', 'terminal.asset.catalog.status', 'terminal.asset.catalog.refresh',
    'terminal.asset.catalog.query', 'terminal.asset.catalog.resolve', 'terminal.asset.cache.status',
    'terminal.asset.cache.query', 'terminal.asset.cache.inspect', 'terminal.asset.cache.reload',
    'terminal.asset.cache.prune', 'terminal.asset.cache.clear', 'terminal.asset.cache.recover',
    'terminal.asset.jobs.submit', 'terminal.asset.jobs.list', 'terminal.asset.jobs.cancel',
    'terminal.asset.jobs.drain', 'terminal.asset.jobs.take', 'terminal.asset.jobs.close',
    'terminal.character.prepare',
}
TERMINAL_SURFACES |= TERMINAL_IMPORT_SURFACES
TERMINAL_EXECUTION_SURFACES = {'terminal.scene.run', 'terminal.scene.export'}
TERMINAL_SURFACES |= TERMINAL_EXECUTION_SURFACES
TERMINAL_WORKFLOW_FEATURES = {
    'tools.authoring-protocol', 'tools.authoring-editing',
    'tools.authoring-imports', 'tools.authoring-execution',
}
TERMINAL_WORKFLOW_SURFACES = {
    'terminal.protocol.discover', 'terminal.project.create', 'terminal.project.open',
    'terminal.project.status', 'terminal.project.close', 'terminal.scene.query',
    'terminal.scene.preview', 'terminal.scene.mutation_status', 'terminal.scene.mutate',
    'terminal.scene.history', 'terminal.scene.save', 'terminal.scene.run',
    'terminal.asset.metadata.write', 'terminal.asset.metadata.read', 'terminal.asset.metadata.release',
    'terminal.asset.catalog.status', 'terminal.asset.catalog.refresh',
    'terminal.asset.cache.status', 'terminal.asset.cache.inspect',
    'terminal.asset.jobs.submit', 'terminal.asset.jobs.drain', 'terminal.asset.jobs.take',
}
FEATUREWORLD_CASES = [
    'featureworld.components', 'featureworld.commands', 'featureworld.batches-history',
    'featureworld.retries', 'featureworld.persistence', 'featureworld.asset-identity',
    'featureworld.asset-import', 'featureworld.asset-jobs', 'featureworld.asset-pipeline',
    'featureworld.gltf-source', 'featureworld.gltf-geometry', 'featureworld.gltf-textures',
    'featureworld.gltf-assets', 'featureworld.render-components', 'featureworld.prepared-content',
    'featureworld.scene-extraction', 'featureworld.client-export',
    'featureworld.rigid-bodies', 'featureworld.prefab-instances', 'featureworld.script-spawning',
    'featureworld.prefab-workflows', 'featureworld.play-lifecycle', 'featureworld.input-actions',
    'featureworld.audio-spatial', 'featureworld.script-audio',
]


def check(condition, message):
    if not condition:
        raise ValueError(message)


def audit(manifest, cpu, gpu, registered, declared):
    errors = validate_contract.validate_manifest(manifest)
    check(not errors, 'Invalid manifest: ' + '; '.join(errors))
    check(not validate_contract.validate_surface_files(manifest, ROOT), 'Missing or escaping fixture/source')
    cases = manifest['featureworld']['case_ids']
    check(cases == FEATUREWORLD_CASES, 'Independent FeatureWorld case inventory drift')
    check(cpu['suites'].get('featureworld') == cases, 'Manifest/native suite drift')
    check([c for c in cpu['cases'] if c.startswith('featureworld.')] == cases, 'Manifest/native case drift')
    gpu_ids = gpu['catalog']['cases']
    check(gpu['format'] == 'shark.scene-execution-cases' and gpu['schema_version'] == 1
          and gpu['mode'] == 'gpu' and gpu['renderer_initialized'] is False
          and len(gpu_ids) == len(set(gpu_ids)), 'Invalid device-free GPU catalog')
    surfaces = manifest['implemented_surface']
    actual = {e['id'] for category in ('components', 'commands') for e in surfaces[category]}
    check(actual == SCENE_SURFACES | GPU_SURFACES | EXPORT_SURFACES | TERMINAL_SURFACES | GAMEPLAY_SURFACES.keys(),
          'Public surface/exercised inventory drift')
    check({e['id'] for e in surfaces['lua_api']} == LUA_CASES.keys() | {'lua.combat-rule'},
          'Lua binding inventory drift')
    check({e['id'] for entries in surfaces.values() for e in entries
           if 'featureworld.play-lifecycle' in e.get('featureworld_cases', [])} == PLAY_SURFACES | {'lua.hud.show'},
          'Play lifecycle coverage drift')
    # These tests share CMake target guards with the respective profile markers.
    # A disabled target still needs its literal CTest declaration below.
    server_tests = {'shark.server.movement', 'shark.server.combat', 'shark.server.gameplay-lifecycle',
                    'shark.wayfarer.entry', 'shark.wayfarer.quests', 'shark.wayfarer.trade', 'shark.wayfarer.social', 'shark.wayfarer.hud',
                    'shark.storage.characters',
                    'shark.wayfarer.inventory', 'shark.storage.inventory', 'shark.wayfarer.equipment'}
    other_profile = {}
    if 'shark.storage.store' not in registered:
        other_profile.update(dict.fromkeys(GAMEPLAY_SURFACES, server_tests))
        other_profile['lua.combat-rule'] = {'shark.server.combat', 'shark.wayfarer.equipment',
                                            'shark.wayfarer.quests'}
        other_profile['terminal.scene.physics'] = {'shark.server.play-acceptance'}
    if 'shark.editor.dependencies' not in registered:
        other_profile.setdefault('terminal.scene.physics', set()).add('shark.editor.gui-adapter')
    if 'shark.wayfarer.hud-layout' not in registered:
        other_profile.setdefault('wayfarer.hud.render', set()).add('shark.wayfarer.hud-layout')
    if 'shark.client.offscreen-cli' not in registered:
        other_profile['graphics.prefab-lifetimes'] = {'shark.client.scene-render-cli'}
    rows = []
    covered = set()
    for category, entries in surfaces.items():
        for entry in entries:
            tests = entry['test_ids']
            check(len(tests) == len(set(tests)) and set(tests) <= registered | declared,
                  'Unknown/duplicate CTest mapping: ' + entry['id'])
            if entry['id'] in TERMINAL_WORKFLOW_FEATURES:
                check('shark.tools.authoring-workflow-process' in tests
                      and 'tools/tests/test_authoring_workflow_process.py' in entry['test_sources']
                      and {'examples/terminal_authoring.py',
                           'tools/tests/test_authoring_workflow_process.py'} <= set(entry['fixtures']),
                      'Connected terminal workflow fixture drift')
            if entry['id'] in TERMINAL_WORKFLOW_SURFACES:
                check('shark.tools.authoring-workflow-process' in tests
                      and 'tools/tests/test_authoring_workflow_process.py' in entry['test_sources']
                      and 'examples/terminal_authoring.py' in entry['fixtures'],
                      'Connected terminal method mapping drift')
            if category in ('components', 'commands', 'lua_api'):
                check(set(tests) - registered <= other_profile.get(entry['id'], set()),
                      'Public scene surface lacks tests in this profile: ' + entry['id'])
            check(set(entry.get('gpu_case_ids', [])) <= set(gpu_ids), 'Unknown native GPU case: ' + entry['id'])
            mapped = entry.get('featureworld_cases', [])
            if entry['id'] == 'wayfarer.connected-replicas':
                check(category == 'features'
                      and {'shark.wayfarer.hud-layout', 'shark.server.regions'} <= set(tests)
                      and 'tests/wayfarer_replica_geometry_tests.cpp' in entry['test_sources']
                      and {'tests/wayfarer_replica_gpu_tests.cpp',
                           'tests/wayfarer_replicas_process.py'} <= set(entry['fixtures'])
                      and not mapped and entry.get('external_fixture_reason', '').strip(),
                      'Connected replica fixture mapping drift')
            if entry['id'] in SCENE_SURFACES:
                check(mapped, 'Exercised surface lost its FeatureWorld mapping: ' + entry['id'])
                covered.update(mapped)
            if entry['id'] in SCENE_CASES:
                expected = [SCENE_CASES[entry['id']]]
                if entry['id'] in {'component.audio-source', 'component.audio-listener'}:
                    expected.append('featureworld.audio-spatial')
                check(mapped == expected, 'Scene case drift: ' + entry['id'])
            if entry['id'] in PLAY_SURFACES:
                check(mapped == ['featureworld.play-lifecycle']
                      and {'shark.tools.featureworld', 'shark.tools.featureworld-process',
                           'shark.server.play-acceptance', 'shark.tools.authoring-editing-process',
                           'shark.editor.physics'} <= set(tests)
                      and 'tools/tests/test_authoring_editing_process.py' in entry['test_sources'],
                      'Play lifecycle fixture drift: ' + entry['id'])
            if entry['id'] in LUA_CASES:
                case = LUA_CASES[entry['id']]
                owner = ('shark.core.runtime-spawning' if case == 'featureworld.script-spawning'
                         else 'shark.core.script-runtime')
                expected = [case]
                if entry['id'].startswith('lua.audio.'):
                    expected.append('featureworld.script-audio')
                check(mapped == expected and {owner, 'shark.tools.featureworld-process'} <= set(tests),
                      'Lua binding exercise drift: ' + entry['id'])
                covered.update(mapped)
            if entry['id'] == 'lua.combat-rule':
                check(not mapped and entry.get('external_fixture_reason', '').strip()
                      and {'shark.core.combat-rules', 'shark.server.combat'} <= set(tests),
                      'Combat Lua fixture drift')
            if entry['id'] in GAMEPLAY_SURFACES:
                check(not mapped and entry.get('external_fixture_reason', '').strip()
                      and GAMEPLAY_SURFACES[entry['id']] in tests,
                      'Gameplay fixture drift: ' + entry['id'])
            if entry['id'] == 'graphics.prefab-lifetimes':
                check(not mapped and not entry.get('gpu_case_ids')
                      and entry.get('external_fixture_reason', '').strip()
                      and {'shark.client.scene-render-cli', 'shark.tooling.scene-render-smoke'} <= set(tests),
                      'Prefab GPU fixture drift')
            if entry['id'] == 'tools.scene-runner.gpu':
                check(not mapped and set(entry.get('gpu_case_ids', [])) == set(gpu_ids)
                      and entry.get('external_fixture_reason', '').strip(), 'GPU external fixture drift')
            if entry['id'] == 'graphics.scene.render':
                check(not mapped and not entry.get('gpu_case_ids')
                      and entry.get('external_fixture_reason', '').strip()
                      and {'tests/scene_render_smoke.cpp', 'tools/scene_render_smoke.py',
                           'tests/runtime_scene_prepare.cpp', 'tests/runtime_scene_lifecycle.cpp',
                           'tools/runtime_scene_smoke.py'} <= set(entry['fixtures'])
                      and {'shark.tooling.scene-render-smoke', 'shark.tooling.runtime-scene-smoke'} <= set(tests),
                      'Scene viewport/Runtime external fixture drift')
            if entry['id'] == 'terminal.scene.capture':
                check(not mapped and not entry.get('gpu_case_ids')
                      and entry.get('external_fixture_reason', '').strip()
                      and {'tools/tests/test_authoring_artifact_process.py',
                           'tools/runtime_scene_smoke.py', 'tools/scene_render_smoke.py',
                           'examples/terminal_authoring.py'} <= set(entry['fixtures'])
                      and 'tools/tests/test_authoring_artifact_process.py' in entry['test_sources']
                      and {'shark.tools.authoring-execution-process', 'shark.tooling.scene-render-smoke'} <= set(tests),
                      'Terminal capture external GPU fixture drift')
            if entry['id'] in EXPORT_SURFACES:
                check(not mapped and entry.get('external_fixture_reason', '').strip()
                      and {'shark.tools.client-export-process', 'shark.tooling.runtime-package'} <= set(tests)
                      and 'tests/runtime_scene_prepare.cpp' in entry['fixtures'],
                      'Standalone export process fixture drift')
            if entry['id'] in TERMINAL_SURFACES:
                editing = entry['id'] in TERMINAL_EDITING_SURFACES
                terminal_test = 'authoring-editing-process' if editing else 'authoring-protocol-process'
                terminal_source = 'authoring_editing_process' if editing else 'authoring_protocol_process'
                if entry['id'] in TERMINAL_IMPORT_SURFACES:
                    terminal_test, terminal_source = 'authoring-import-process', 'authoring_import_process'
                if entry['id'] in TERMINAL_EXECUTION_SURFACES:
                    terminal_test, terminal_source = 'authoring-execution-process', 'authoring_execution_process'
                check(not mapped and entry.get('external_fixture_reason', '').strip()
                      and 'shark.tools.' + terminal_test in tests
                      and 'tools/tests/test_' + terminal_source + '.py' in entry['test_sources'],
                      'Terminal protocol process fixture drift')
                if entry['id'] == 'terminal.scene.export':
                    check('shark.tools.client-export-process' in tests
                          and 'tools/tests/test_authoring_artifact_process.py' in entry['fixtures']
                          and 'examples/terminal_authoring.py' in entry['fixtures']
                          and 'tools/tests/test_authoring_artifact_process.py' in entry['test_sources'],
                          'Terminal same-owner export fixture drift')
            rows.append({'id': entry['id'], 'category': category, 'featureworld_cases': mapped,
                         'registered_tests': sorted(set(tests) & registered),
                         'declared_other_profile_tests': sorted(set(tests) - registered)})
    check(covered == set(cases), 'Native FeatureWorld case has no public surface exercise')
    return rows


def inspect_execution(value, output, status):
    check(value['format'] == 'shark.scene-execution' and type(value['schema_version']) is int
          and value['schema_version'] == 1 and value['mode'] == 'cpu'
          and value['renderer_initialized'] is False and value['status'] == status,
          'Invalid supervisor result')
    check(value == scene_runner.read_json(output/'result.json'), 'Published result differs from stdout')
    check(value['artifacts'] == scene_runner.artifacts(output), 'Artifact inventory/hash drift')
    check(value['cpu'] == scene_runner.read_json(output/'native-result.json'), 'Native publication drift')
    check(value['cpu']['status'] == status and value['cpu']['renderer_initialized'] is False,
          'Native/supervisor status drift')
    check(value['run_id'] == 'qualification' and value['revision'] == 'qualification', 'Caller context lost')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runner', type=Path, required=True)
    parser.add_argument('--build-dir', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    summary = {'format': 'shark.scene-qualification', 'schema_version': 1, 'status': 'FAIL',
               'gpu_qualification': 'NOT_RUN', 'commands': [], 'negative_controls': []}
    output = args.output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)

    def call(name, command, expected=0):
        process = run_process([str(a) for a in command], cwd=ROOT, timeout=15)
        summary['commands'].append({'name': name, 'exit_code': process.returncode,
                                    'timed_out': process.timed_out, 'cleanup_errors': list(process.cleanup_errors)})
        check(process.returncode == expected and not process.timed_out and not process.cleanup_errors
              and not process.stderr.strip(), name + ': ' + process.stdout[-2048:] + process.stderr[-1024:])
        return scene_runner.decode(process.stdout)

    def reject(name, action):
        try:
            action()
        except (ValueError, scene_runner.RequestError):
            summary['negative_controls'].append(name)
        else:
            raise ValueError('False coverage/result accepted: ' + name)

    try:
        manifest = scene_runner.read_json(ROOT/'docs/coverage/requirements.json')
        cpu = scene_runner.cpu_catalog(args.runner.resolve())
        gpu = call('gpu-device-free-discovery', [sys.executable, ROOT/'tools/scene_runner.py', '--mode', 'gpu', '--list-cases'])
        # CTest discovery writes Testing/Temporary even with --show-only. Read
        # the real generated registration tree through a private metadata root,
        # so nested discovery cannot overwrite its enclosing CTest's logs.
        with tempfile.TemporaryDirectory(prefix='shark-ctest-discovery-', dir=output.parent) as temporary:
            discovery = Path(temporary)
            build = args.build_dir.resolve().as_posix()
            check(']=]' not in build, 'Unsupported CMake bracket delimiter in build path')
            (discovery/'CTestTestfile.cmake').write_text('subdirs([=['+build+']=])\n', encoding='utf-8')
            inventory = call('current-ctest-inventory', ['ctest', '--test-dir', discovery, '--show-only=json-v1'])
        registered = {t['name'] for t in inventory['tests']}
        # Literal declarations identify optional/other-profile fixtures, not
        # passing executions. The closing gate separately checks actual results.
        declared = set()
        for path in (ROOT/'tests/CMakeLists.txt', ROOT/'probes/graphics/CMakeLists.txt'):
            source = path.read_text(encoding='utf-8')
            for name in re.findall(r'add_test\s*\(\s*NAME\s+"?([^"\s)]+)', source):
                if '${shark_application_lower}' in name:
                    applications = re.search(r'foreach\(shark_application IN ITEMS ([A-Za-z ]+)\)', source)
                    check(applications is not None, 'Unknown application registration template')
                    declared.update(name.replace('${shark_application_lower}', app.lower())
                                    for app in applications[1].split())
                elif re.fullmatch(r'shark\.[a-z0-9.-]+', name):
                    declared.add(name)
        summary['coverage'] = audit(manifest, cpu, gpu, registered, declared)
        summary['scene_surfaces'] = sorted(SCENE_SURFACES)
        summary['external_gpu_surfaces'] = sorted(GPU_SURFACES)
        summary['external_export_surfaces'] = sorted(EXPORT_SURFACES)
        summary['external_terminal_surfaces'] = sorted(TERMINAL_SURFACES)
        summary['external_gameplay_surfaces'] = sorted(GAMEPLAY_SURFACES)
        summary['source_sha256'] = {name: scene_runner.sha(ROOT/name) for name in (
            'docs/coverage/requirements.json', 'assets/FeatureWorld/FeatureWorld.sharkproject',
            'assets/FeatureWorld/scenes/FeatureWorld.sharkscene')}
        mutations = {
            'missing-surface': lambda m: m['implemented_surface']['components'].pop(),
            'stale-test': lambda m: m['implemented_surface']['commands'][1]['test_ids'].append('shark.unknown.fixture'),
            'duplicate-test': lambda m: m['implemented_surface']['commands'][1]['test_ids'].append(m['implemented_surface']['commands'][1]['test_ids'][0]),
            'missing-test': lambda m: m['implemented_surface']['commands'][1].update(test_ids=[]),
            'stale-gpu-case': lambda m: next(entry for entry in m['implemented_surface']['commands']
                if entry['id'] == 'tools.scene-runner.gpu').update(gpu_case_ids=['gpu.unknown']),
            'missing-gpu-reason': lambda m: next(entry for entry in m['implemented_surface']['commands']
                if entry['id'] == 'tools.scene-runner.gpu').pop('external_fixture_reason'),
            'missing-play-acceptance': lambda m: next(entry for entry in m['implemented_surface']['features']
                if entry['id'] == 'physics.authoring-preview')['test_ids'].remove('shark.server.play-acceptance'),
            'stale-play-case': lambda m: next(entry for entry in m['implemented_surface']['commands']
                if entry['id'] == 'terminal.scene.physics').update(featureworld_cases=['featureworld.rigid-bodies']),
            'missing-lua-binding': lambda m: m['implemented_surface']['lua_api'].pop(),
            'missing-scene-mapping': lambda m: m['implemented_surface']['components'][0].update(featureworld_cases=[]),
            'missing-fixture': lambda m: m['implemented_surface']['components'][0]['fixtures'].append('assets/FeatureWorld/missing.fixture'),
            'missing-connected-workflow': lambda m: next(
                entry for entry in m['implemented_surface']['features']
                if entry['id'] == 'tools.authoring-execution')['fixtures'].remove('examples/terminal_authoring.py'),
        }
        for name, mutate in mutations.items():
            changed = copy.deepcopy(manifest); mutate(changed)
            reject(name, lambda: audit(changed, cpu, gpu, registered, declared))
        stale = copy.deepcopy(cpu); stale['suites']['featureworld'] = stale['suites']['featureworld'][:-1]
        reject('native-suite-drift', lambda: audit(manifest, stale, gpu, registered, declared))
        stale_gpu = copy.deepcopy(gpu); stale_gpu['catalog']['cases'].append('gpu.unknown')
        reject('gpu-discovery-drift', lambda: audit(manifest, cpu, stale_gpu, registered, declared))
        reject('missing-profile-tests', lambda: audit(manifest, cpu, gpu, set(), declared))
        with tempfile.TemporaryDirectory(prefix='shark-scene-qualification-', dir=output.parent) as temporary:
            folder = Path(temporary); scratch = folder/'scratch'; scratch.mkdir()
            project = folder/'caf\u00e9 \u4e16\u754c'; (project/'scenes').mkdir(parents=True)
            fixture = ROOT/'assets/FeatureWorld'
            source_paths = (Path('FeatureWorld.sharkproject'), Path('scenes/FeatureWorld.sharkscene'))
            source_hashes = {p: scene_runner.sha(fixture/p) for p in source_paths}
            for path in source_paths:
                shutil.copyfile(fixture/path, project/path)
            base = [sys.executable, ROOT/'tools/scene_runner.py', '--mode', 'cpu', '--executable', args.runner.resolve(),
                    '--run-id', 'qualification', '--revision', 'qualification', '--seed', '1337', '--ticks', '3', '--hz', '20']
            good = call('saved-world-through-supervisor', [*base, '--case', 'featureworld', '--project',
                        project/'FeatureWorld.sharkproject', '--workspace', scratch, '--output', folder/'good'])
            inspect_execution(good, folder/'good', 'PASS')
            check([c['id'] for c in good['cpu']['cases']] == manifest['featureworld']['case_ids']
                  and all(c['status'] == 'PASS' and c['ticks_completed'] == 3 and c['assertions'] > 0
                          for c in good['cpu']['cases']), 'Mapped cases did not all execute successfully')
            failed = call('assertion-through-supervisor', [*base, '--case', 'intentional-failure', '--output', folder/'failed'], 1)
            inspect_execution(failed, folder/'failed', 'FAIL')
            case = failed['cpu']['cases'][0]
            check(len(failed['cpu']['cases']) == 1 and case['id'] == 'intentional-failure' and case['status'] == 'FAIL'
                  and failed['exit_code'] == 1 and failed['process']['exit_code'] == 1
                  and case['failure']['kind'] == 'assertion' and case['failure']['phase'] == 'tick'
                  and case['failure']['tick'] == 0
                  and case['failure']['error']['entity_id'] == '10000000-0000-4000-8000-000000000004',
                  'Assertion lost failure, tick, phase, case or entity context')
            for field, value in [('status', 'PASS'), ('renderer_initialized', True), ('artifacts', [])]:
                altered = copy.deepcopy(failed); altered[field] = value
                reject('altered-' + field, lambda: inspect_execution(altered, folder/'failed', 'FAIL'))
            native = folder/'failed/native-result.json'; original = native.read_bytes()
            native.write_bytes(original+b' ')
            reject('altered-native-bytes', lambda: inspect_execution(failed, folder/'failed', 'FAIL'))
            native.write_bytes(original)
            inspect_execution(failed, folder/'failed', 'FAIL')
            summary['executions'] = {'passing': good, 'intentional_failure': failed}
            summary['evidence_scope'] = 'Published files, stdout, native payloads and all artifact hashes were compared before managed temporary cleanup; snapshots are embedded here.'
            check(not list(scratch.iterdir()), 'Saved-world scratch leaked')
            check(all(scene_runner.sha(fixture/p) == source_hashes[p] and scene_runner.sha(project/p) == source_hashes[p]
                      for p in source_paths), 'Saved-world input changed')
        summary['status'] = 'PASS'
    except Exception as error:
        summary['error'] = repr(error)
    summary['checks'] = len(summary['commands']) + len(summary['negative_controls'])
    output.write_text(json.dumps(summary, indent=2)+'\n', encoding='utf-8')
    print(json.dumps({**{k: summary[k] for k in ('status', 'checks', 'negative_controls')}, 'error': summary.get('error')}))
    return 0 if summary['status'] == 'PASS' else 1


if __name__ == '__main__':
    raise SystemExit(main())
