#!/usr/bin/env python3
"""Build FujiMod for a generated body target; dual boot is the default image.

Release/debug select compiler settings and debug-only sources. Builds run in
this checkout. The bundle's fingerprint covers the working-tree contents of the
tracked files the build reads, scoped to that body; HEAD commits, the edited
file set and the date are recorded as provenance only, so a commit, an
unrelated edit or a new calendar day does not invalidate a build's inputs.
This command performs no camera access, walkthrough or publication.
"""
import argparse
from contextlib import redirect_stderr, redirect_stdout
import fcntl
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[1]
# The X-Processor 4 SD boot v2 image: an install SD card that installs the SD autostart and a rescue SD card.
XP4_V2='xp4-sd-boot-v2'
XP4_MANUAL='xp4-sd-boot-v2-manual'
# The X-Processor 5 SD boot v2 SD card: FujiMod beside the firmware installed in the camera.
XP5_V2='xp5-sd-boot-v2'
# The X-Processor Pro SD boot v2 image: a release-store loader with SD autostart and a first-install SD card.
XPP_V2='xpp-sd-boot-v2'
XPP_MANUAL='xpp-sd-boot-v2-manual'
from tools import checked_inputs, firmware_registry
from emulator.viewer.xe3_132 import startup as xe3_startup
from tools.bringup import applicability
from tools.build_input_scope import module_closure as tool_modules
from tools.release import community
from decomp.tools import build_process, build_progress, mod_ninja, mod_region_room, mod_sd_card_a7
from decomp.tools.ninja_artifacts import clone_generation
from decomp.tools.build_timing import timed

SOURCE_PATHS=('decomp','tools','toolchains','firmware','catalog','.gitmodules','pyproject.toml','uv.lock')
FIRMWARE_METADATA={'.json','.tsv','.txt','.md'}
_OUTPUT_LEASES={}
_ACTIVE_OUTPUT_BUILDS=set()


def _output_lock(directory, *, exclusive):
    directory=Path(directory).resolve()
    lock_path=directory.with_name(f'.{directory.name}.build.lock')
    lock_path.parent.mkdir(parents=True,exist_ok=True)
    lock=lock_path.open('a')
    fcntl.flock(lock,fcntl.LOCK_EX if exclusive else fcntl.LOCK_SH)
    current,held=os.stat(lock_path),os.fstat(lock.fileno())
    if (current.st_dev,current.st_ino)!=(held.st_dev,held.st_ino):
        lock.close()
        return _output_lock(directory,exclusive=exclusive)
    return lock


def _retain_output_lease(directory):
    directory=Path(directory).resolve()
    if directory in _OUTPUT_LEASES or directory in _ACTIVE_OUTPUT_BUILDS:
        return
    _OUTPUT_LEASES[directory]=_output_lock(directory,exclusive=False)


def _mark_output_used(directory):
    directory=Path(directory).resolve()
    directory.with_name(f'.{directory.name}.last-used').touch()


def digest(data):return hashlib.sha256(data).hexdigest()

def snapshot_path(snapshot,name,owned):
    """`snapshot/name`, with every directory above it inside the snapshot a real
    directory. `dependencies` links whatever a build does not copy, so a directory
    the capture copies today may still be a link from an earlier build; writes and
    deletes through it would reach the live checkout. Removing the link leaves its
    target untouched. `owned` holds the directories already checked."""
    snapshot=Path(snapshot);parts=Path(name).parts
    for depth in range(1,len(parts)):
        relative=parts[:depth]
        if relative in owned:continue
        directory=snapshot.joinpath(*relative)
        if directory.is_symlink():directory.unlink()
        directory.mkdir(parents=True,exist_ok=True)
        owned.add(relative)
    return snapshot/name


def git(repository,*args):return subprocess.check_output(['git',*args],cwd=repository).decode()


def working_hash(path,name):
    try:
        data=os.readlink(path).encode() if path.is_symlink() else path.read_bytes()
    except FileNotFoundError as error:
        raise ValueError('Tracked input is missing: '+name) from error
    return digest(data)


def tracked_names(repository,paths):
    """Tracked regular files and symlinks under `paths`, by repository path.

    Git records a symlink by its target text, so its hash covers the text a
    build opens, not the file it points at. Nested checkouts are not inputs."""
    if not Path(repository).is_dir():
        raise ValueError('Tracked inputs are missing a checkout: '+str(repository))
    output=git(repository,'ls-files','-s','-z','--',*paths).split('\0')
    names=[]
    for entry in output:
        if not entry:continue
        metadata,name=entry.split('\t',1)
        if metadata.split()[0]!='160000':names.append(name)
    return names


def input_paths(target,image_mode='sd-boot-v1-dual-boot'):
    """The checkout paths whose tracked contents a bundle for `target` reads.

    This is the input closure of the build, not the whole repository: another
    body's decomp ledger, facts and catalog documents do not participate, and
    neither does FujiMod source the image build never opens. SD boot v2 reads
    the whole public checkout, so that mode keeps the entire submodule. The
    loader-mods SD card with the SD boot v2 automatic start builds its
    automatic-start files the same way, so it reads the same closure plus the
    loader-mods catalog."""
    entry=firmware_registry.load(target)
    from tools.bringup import catalog_files
    private=['decomp','tools','toolchains','catalog','firmware/body-identities.json',
             'firmware/'+str(entry.get('model_slug') or entry['id']),'firmware/mapped',
             '.gitmodules','pyproject.toml','uv.lock']
    if target == xe3_startup.FIRMWARE:
        private.append('emulator/viewer/xe3_132/startup.py')
    automatic=image_mode=='sd-boot-v2' or selects_automatic_start(target,image_mode)
    if image_mode=='sd-boot-v2':public=['.']
    else:
        public=['catalog']
        if target_arch(target)=='aarch64':
            # The XP5 image is packaged by the recovery crate's startup builder.
            public+=['Cargo.toml','Cargo.lock','crates']
        catalog=catalog_files.catalog_directory(entry)
        if catalog is not None:private.append(str(catalog.relative_to(ROOT)))
    if automatic:
        public=['.']
        private+=['firmware/exr-processor/sd-boot-v2-stage2','firmware/exr-processor/sd-boot-v2-stage3']
    if image_mode in (XPP_V2, XPP_MANUAL):
        # Both XPP modes compile the fixed loader and read the boot ROM.
        public=['.']
        private.append('firmware/x-processor-pro')
    return private,public


# Prose, tests and generated walkthrough sources are not compilation inputs;
# hashing them would move the fingerprint whenever someone writes notes or a
# walkthrough, which no build reads.
INPUT_PROSE={'.md','.html'}
INPUT_GENERATED_DIRS={'tests','walkthroughs','mockups','gen'}


def private_input(name,target,image_mode):
    parts=Path(name).parts
    if Path(name).suffix in INPUT_PROSE or INPUT_GENERATED_DIRS & set(parts):return False
    if parts[:2]==('decomp','out'):
        # The mod builder's own ninja cache: build output, never a build input,
        # even when a snapshot commit tracked some of it.
        return False
    if name.endswith('.py') and parts[0]=='tools' and name not in tool_modules():
        # A script no build executes cannot change what a build produces. Stage
        # runners that only launch a build record its command line in a progress
        # record instead, so editing them leaves the fingerprint alone.
        return False
    if 'progress' in parts:
        # Stage records say what a run concluded; no build reads them, and a stage
        # writing its own record would otherwise stale the input it just recorded.
        return False
    if name.startswith('firmware/'):
        if name.startswith(('firmware/exr-processor/sd-boot-v2-stage2/','firmware/exr-processor/sd-boot-v2-stage3/')):
            return image_mode=='sd-boot-v2' or selects_automatic_start(target,image_mode)
        if image_mode in (XPP_V2, XPP_MANUAL) and name.startswith('firmware/x-processor-pro/'):
            return not Path(name).name.startswith('test_')
        return Path(name).suffix in FIRMWARE_METADATA
    if name.startswith('decomp/firmwares/') and len(parts)>2:
        # Stock-choice peers are read for their generated choice inputs only.
        return parts[2]==target or parts[-1]=='stock-choice-inputs.json'
    return True


def public_input(name,body,image_mode):
    if (name.startswith('catalog/progress/')
            or name in ('catalog/schemas/progress.generated.schema.json',
                        'catalog/schemas/progress-override.generated.schema.json')):
        # Published bring-up progress, written from stage records that no build
        # reads; hashing it would stale mod-target whenever the document is written.
        return False
    if image_mode!='sd-boot-v2' and (Path(name).suffix in INPUT_PROSE or INPUT_GENERATED_DIRS & set(Path(name).parts)):
        return False
    parts=name.split('/')
    if image_mode!='sd-boot-v2' and len(parts)>2 and parts[0]=='catalog' and parts[1] in ('firmware','bodies'):
        return parts[2]==body
    return True


def input_names(target,image_mode='sd-boot-v1-dual-boot'):
    """Tracked paths whose file contents a bundle build of this body reads."""
    entry=firmware_registry.load(target)
    from tools.bringup import catalog_files
    private,public=input_paths(target,image_mode)
    body=catalog_files.body_id(entry)
    names=[name for name in tracked_names(ROOT,private) if private_input(name,target,image_mode)]
    names+=['fujimod/'+name for name in tracked_names(ROOT/'fujimod',public)
            if public_input(name,body,image_mode)]
    return sorted(names)


def input_files(target,image_mode='sd-boot-v1-dual-boot'):
    """Hash the working-tree bytes of every tracked input the build reads.

    This is the single input identity shared by the bundle build, the compiled
    mod requirements and bring-up status. It covers only contents: HEAD
    commits, the set of edited files and the build date are provenance in
    `source_fingerprint`, never part of the hash. A build that reads the same
    bytes therefore keeps its fingerprint across commits, dirty drafts and
    calendar days."""
    return {name:input_hash(ROOT/name,name,target) for name in input_names(target,image_mode)}


def input_hash(path,name,target):
    """One input's hash in `input_files`; `path` is `name` in the checkout being hashed."""
    if name==f'decomp/mods/targets/{target}.json':
        # A target's region placement is the mod target stage's own result,
        # not a compilation input. Hashing it would make every regeneration
        # stale against the placement it just wrote.
        value=json.loads(path.read_bytes())
        for key in ('regions','region','bss_clears','region_status','notes','spill_regions'):value.pop(key,None)
        return digest(json.dumps(value,sort_keys=True).encode())
    if name.endswith('/facts.json'):
        # The mod target stage records this fingerprint inside the body's facts
        # document. Hashing the recorded value would make every regeneration stale
        # against the digest it just wrote, so hash the document without it; the
        # compiled requirements it describes still move the hash.
        value=json.loads(path.read_bytes())
        requirements=value.get('facts',{}).get('mod_requirements')
        if isinstance(requirements,dict) and isinstance(requirements.get('value'),dict):
            requirements['value'].pop('input_sha256',None)
        return digest(json.dumps(value,sort_keys=True).encode())
    return working_hash(path,name)


def input_digest(files):
    """The content fingerprint of a `input_files` map or a build's recorded map."""
    return digest(json.dumps(dict(sorted(files.items())),sort_keys=True).encode())


def differs_from_head(paths,repository=None):
    return subprocess.run(['git','diff','--quiet','HEAD','--',*paths],
                          cwd=ROOT if repository is None else repository).returncode!=0


def selection_path():
    """The shared selection beside the code being run, so a fixture root reads its own."""
    return ROOT/'decomp/mods/fujimod.json'


def read_selection(target, *, firmware_entry=None, profile=None, camera_test=False,
                   device_selector=None, subset=None, leave_out=()):
    """The shared selection every body builds, with a personal `profile`'s defaults.

    `camera_test` adds the selection's `camera_test` mods: development tools
    for camera test bundles (A/B and sitting cards), never a release.
    `subset` builds only the mods of one of the selection's named `subsets`
    (`capture-only`: no UI, so stock draws every pixel).
    `leave_out` names mods a local build does without, required ones too; the
    selection records them as `left_out`. A required mod that needs one of them
    refuses the build.

    A profile (`decomp/mods/profiles/`) names its target, the features it
    `hide`s by default (lib/features; the mods are still built) and `options`
    laid over the selection's."""
    entry=firmware_entry or firmware_registry.load(target)
    spec=json.loads(selection_path().read_bytes())
    if spec.get('schema')!=1 or spec.get('name')!='fujimod':
        raise ValueError('Expected the shared FujiMod selection')
    rejected=[name for name in spec.get('mods',[]) if name in spec.get('excluded',{})]
    if rejected:
        raise ValueError(f'FujiMod selection for {target} lists excluded mods: '+', '.join(rejected))
    tools=spec.pop('camera_test',[])
    if (not isinstance(tools,list) or set(tools)&set(spec.get('mods',[]))
            or not all((ROOT/f'decomp/mods/{name}/mod.json').is_file() for name in tools)):
        raise ValueError('FujiMod camera_test must list mods the selection does not')
    scopes=spec.pop('camera_test_targets',{})
    known=firmware_registry.entries()
    if not isinstance(scopes,dict) or any(
            name not in tools or not isinstance(ids,list) or not ids
            or not all(isinstance(key,str) and key in known for key in ids)
            for name,ids in scopes.items()):
        raise ValueError('FujiMod camera_test_targets must map test mods to firmware ids')
    test_options=spec.pop('camera_test_options',{})
    if not isinstance(test_options,dict) or any(
            name not in tools or not isinstance(owners,dict)
            or any(not isinstance(flags,dict) for flags in owners.values())
            for name,owners in test_options.items()):
        raise ValueError('FujiMod camera_test_options must map camera test mods to owner options')
    tools=[name for name in tools if name not in scopes or target in scopes[name]]
    names=[*spec.get('mods',[]),*tools] if camera_test else spec.get('mods')
    # Mods only some bodies build: ports that no other body's selection may gain.
    own=spec.pop('firmware_mods',{})
    if not isinstance(own,dict) or any(
            firmware_id not in known or not isinstance(added,list) or not added
            or any(not isinstance(name,str) for name in added) or len(set(added))!=len(added)
            or set(added)&{*spec.get('mods',[]),*tools} or set(added)&set(spec.get('excluded',{}))
            for firmware_id,added in own.items()):
        raise ValueError('FujiMod firmware_mods must map firmware ids to unique mods the shared selection does not list')
    subsets=spec.pop('subsets',{})
    if (not isinstance(subsets,dict) or any(not isinstance(v,dict) or set(v)!={'description','mods'}
                                             or not set(v['mods'])<=set(names) for v in subsets.values())):
        raise ValueError('FujiMod subsets map names to {"description": text, "mods": [selected mods]}')
    if not isinstance(names,list) or not names or len(set(names))!=len(names):
        raise ValueError('FujiMod selection must contain unique mod names')
    def offered(firmware_id):return {*names,*own.get(firmware_id,())}
    for name in [*names,*sorted({name for added in own.values() for name in added})]:
        # A mod can exist as a generation's own package alone (focal-editor/xpp).
        if (not isinstance(name,str) or Path(name).name!=name
                or not any((ROOT/'decomp/mods'/name/part/'mod.json').is_file() for part in ('','xpp','xp4'))):
            raise ValueError('Unknown FujiMod mod: '+str(name))
    required=spec.get('required',{})
    excluded=spec.get('excluded',{})
    if not isinstance(required,dict):
        raise ValueError('FujiMod required must map firmware ids to lists of mod names')
    if not isinstance(excluded,dict):
        raise ValueError('FujiMod excluded must map mod names to reasons')
    for firmware_id,mods_for_firmware in required.items():
        if firmware_id not in known:
            raise ValueError('FujiMod required lists a firmware this selection does not build: '+str(firmware_id))
        if (not isinstance(mods_for_firmware,list)
                or len(set(map(str,mods_for_firmware)))!=len(mods_for_firmware)):
            raise ValueError(f'FujiMod required mods for {firmware_id} must be a list of unique mod names')
        for name in mods_for_firmware:
            if not isinstance(name,str) or name not in offered(firmware_id):
                raise ValueError(f'{name} is required on {firmware_id} but is not a selected mod')
            if name in excluded:
                raise ValueError(f'FujiMod selection excludes required mod {name}')
    # A body whose mod region is full leaves out the mods `omitted` lists for it.
    omitted=spec.get('omitted',{})
    if not isinstance(omitted,dict):
        raise ValueError('FujiMod omitted must map firmware ids to {reason, mods}')
    for firmware_id,record in omitted.items():
        if firmware_id not in known:
            raise ValueError('FujiMod omitted lists a firmware this selection does not build: '+str(firmware_id))
        if (not isinstance(record,dict) or set(record)!={'reason','mods'}
                or not isinstance(record['reason'],str) or not record['reason'].strip()
                or not isinstance(record['mods'],list)
                or len(set(map(str,record['mods'])))!=len(record['mods'])):
            raise ValueError(f'FujiMod omitted for {firmware_id} must be {{"reason": text, "mods": [unique names]}}')
        for name in record['mods']:
            if name not in offered(firmware_id):
                raise ValueError(f'{name} is omitted on {firmware_id} but is not a selected mod')
            if name in required.get(firmware_id,()):
                raise ValueError(f'{name} is both required and omitted on {firmware_id}')
    unbuilt=spec.get('unbuilt',{})
    if not isinstance(unbuilt,dict):
        raise ValueError('FujiMod unbuilt must map firmware ids to lists of mod names')
    for firmware_id,mods_for_firmware in unbuilt.items():
        if firmware_id not in known:
            raise ValueError('FujiMod unbuilt lists a firmware this selection does not build: '+str(firmware_id))
        if (not isinstance(mods_for_firmware,list)
                or len(set(map(str,mods_for_firmware)))!=len(mods_for_firmware)):
            raise ValueError(f'FujiMod unbuilt mods for {firmware_id} must be a list of unique mod names')
        for name in mods_for_firmware:
            if name not in offered(firmware_id):
                raise ValueError(f'{name} is unbuilt on {firmware_id} but is not a selected mod')
            if name in required.get(firmware_id,()) or name in omitted.get(firmware_id,{}).get('mods',()):
                raise ValueError(f'{name} is unbuilt on {firmware_id} but is also required or omitted there')
    names=[*names,*own.get(target,())]
    leave_out=list(leave_out)
    unknown=[str(name) for name in leave_out if name not in names]
    if unknown:raise ValueError('Cannot leave out what the FujiMod selection does not list: '+', '.join(unknown))
    left_out=set(omitted.get(target,{}).get('mods',()))|set(leave_out)
    # A mod the body's hardware or stock settings cannot support is never built,
    # even when the shared selection lists it.
    body=applicability.body_id(entry)
    inapplicable={name:record for name in names
                  if (record:=applicability.inapplicable(body,name))}
    for name in required.get(target,()):
        if name in inapplicable:
            raise ValueError(f'{name} is required on {target} but the body cannot run it: '
                             f'{inapplicable[name].get("reason") or "inapplicable"}')
    if subset is not None:
        if subset not in subsets:raise ValueError('Unknown FujiMod subset: '+str(subset))
        names=list(subsets[subset]['mods'])
    listed=set(names)
    names=[name for name in names if name not in inapplicable and name not in left_out]
    if target == xe3_startup.FIRMWARE:
        from tools.sd_boot.xpp_mods import load_target

        xe3_stock_identity(device_selector)
        definition = load_target(target, device_selector=device_selector)
        manifests = generation_mod_manifests(target, names, device_selector=device_selector)
    else:
        definition = json.loads((ROOT/f'decomp/mods/targets/{target}.json').read_bytes())
        manifests = [selected_manifest(target, name, name in required.get(target, ())) for name in names]
    unported = {name for name, manifest in zip(names, manifests, strict=True)
                if target not in manifest.get('targets', (target,))}
    # A mod that requires a selected mod this body leaves out (unported,
    # inapplicable or omitted) cannot be built for it either: the mods build
    # would add the required mod back to the image.
    requires = {name: set(manifest.get('requires_mods', ()))
                | set(manifest.get('target_requires_mods', {}).get(target, ()))
                for name, manifest in zip(names, manifests, strict=True)}
    while dependent := {name for name in names if name not in unported
                        and requires[name] & (unported | (listed - set(names)))}:
        unported |= dependent
    names = [name for name in names if name not in unported]
    missing = sorted(unported & set(required.get(target, ())))
    if missing:
        needed = sorted(set(leave_out) & set().union(*(requires[name] for name in missing)))
        if needed:
            raise ValueError(f'Cannot leave out {", ".join(needed)} on {target}: required mods need it: '
                             + ', '.join(missing))
        raise ValueError(f'FujiMod selection for {target} lacks required ports: ' + ', '.join(missing))
    if definition['firmware']!=target or definition['firmware_sha256']!=entry['source']['sha256']:
        raise ValueError('FujiMod target differs from the registered update')
    options=target_options(spec,target,known)
    # Apply instrumentation only when its observer survived target and subset filtering.
    for name in names:
        for owner,flags in test_options.get(name,{}).items():
            options[owner]={**options.get(owner,{}),**flags}
    extra={} if subset is None else dict(subset=subset)
    if leave_out:extra['left_out']=sorted(set(leave_out))
    if profile is None:return dict(spec,mods=names,target=target,options=options,**extra)
    options=apply_profile(profile,target,spec['mods'],names,options)
    return dict(spec,mods=names,target=target,options=options,profile=str(profile),**extra)


def apply_profile(path,target,selected,built,options):
    """`options` with the profile's own laid over them; each feature it hides
    compiles with FM_FEATURE_HIDDEN_DEFAULT=1."""
    value=json.loads(Path(path).read_bytes())
    if value.get('schema')!=1 or value.get('name')!='fujimod-profile' or value.get('target')!=target:
        raise ValueError(f'Expected a FujiMod profile for {target}: {path}')
    hide,own=value.get('hide',{}),value.get('options',{})
    if not isinstance(hide,dict) or not isinstance(own,dict) or any(not isinstance(v,dict) for v in own.values()):
        raise ValueError('A FujiMod profile maps hide to {mod: reason} and options to {owner: {FM_NAME: value}}')
    unknown=sorted(set(hide)-set(selected))
    if unknown:raise ValueError('FujiMod profile hides mods the selection does not build: '+', '.join(unknown))
    unbuilt=sorted(owner for owner in own if not owner.startswith('lib-') and owner not in built)
    if unbuilt:raise ValueError('FujiMod profile sets options for mods this body does not build: '+', '.join(unbuilt))
    # A mod this body cannot run is never built, so it has nothing to hide.
    featureless=sorted(name for name in hide if name in built
                       and 'feature' not in json.loads((ROOT/f'decomp/mods/{name}/mod.json').read_bytes()))
    if featureless:raise ValueError('FujiMod profile hides mods without a feature: '+', '.join(featureless))
    merged={owner:dict(values) for owner,values in options.items()}
    for owner,values in own.items():merged[owner]={**merged.get(owner,{}),**values}
    for name in hide:
        if name in built:merged[name]={**merged.get(name,{}),'FM_FEATURE_HIDDEN_DEFAULT':1}
    return merged


def target_options(spec,target,known):
    """`options` with the target firmware's `firmware_options` laid over them."""
    options=spec.get('options',{})
    by_firmware=spec.get('firmware_options',{})
    if not isinstance(by_firmware,dict):
        raise ValueError('FujiMod firmware_options must map firmware ids to options')
    for firmware_id,values in by_firmware.items():
        if firmware_id not in known:
            raise ValueError('FujiMod firmware_options lists a firmware this selection does not build: '+str(firmware_id))
        if not isinstance(values,dict) or any(not isinstance(owner,dict) for owner in values.values()):
            raise ValueError(f'FujiMod firmware_options for {firmware_id} must map mods or lib-NAME libraries to {{FM_NAME: value}}')
    if not isinstance(options,dict):return options
    merged={owner:dict(values) if isinstance(values,dict) else values for owner,values in options.items()}
    for owner,values in by_firmware.get(target,{}).items():
        base=merged.get(owner,{})
        merged[owner]={**(base if isinstance(base,dict) else {}),**values}
    return merged


def request_options(selection):
    """The selection's {owner: {FM_NAME: value}} as a typed Ninja request field."""
    options=selection.get('options',{})
    if not isinstance(options,dict) or any(not isinstance(values,dict) for values in options.values()):
        raise ValueError('FujiMod options must map mods or lib-NAME libraries to {FM_NAME: value}')
    return tuple((owner,tuple(sorted(values.items()))) for owner,values in sorted(options.items()))


def toolchain_tool(path,sha256):
    """Record a host tool where the checkout reaches it, and its bytes.

    A checkout reaches a shared installation through its own `.tools` entry,
    so the path is named relative to the checkout, symlinks left unresolved.
    Naming the installation or the checkout's own location would make the
    receipt depend on where the build runs."""
    path=Path(path)
    try:name=os.path.relpath(path,ROOT)
    except ValueError:return dict(path=str(path),sha256=sha256)
    return dict(path=name,sha256=sha256)


@timed
def source_fingerprint(selection,build_mode='release',image_mode='sd-boot-v1-dual-boot',installable=False,
                       firmware_entry=None,toolchain=None):
    """Record the tracked input contents this bundle build reads.

    `fingerprint` hashes `files` and nothing else: it is the same content-only
    identity `input_files` gives the compiled mod requirements and bring-up
    status, so one input state has one fingerprint everywhere. HEADs, the dirty
    flag and the build date are provenance for the bundle and its compiled
    build-info strings; they never enter the hash."""
    from decomp.tools import mod
    from decomp.tools import mod_availability
    mod.check_build_mode(build_mode)
    private,public=input_paths(selection['target'],image_mode)
    entry=firmware_entry or firmware_registry.load(selection['target'])
    files=dict(sorted(input_files(selection['target'],image_mode).items()))
    backend=target_backend(selection['target'])
    if toolchain is None and backend=='xp4':
        from decomp.tools import build_cpu, build_toolchain
        profile=build_cpu.for_firmware(entry)
        tools=build_toolchain.resolve(profile.toolchain,ROOT,None)
        build_toolchain.verify_host_tools(profile.toolchain,ROOT,tools.root)
        toolchain={name:toolchain_tool(tools.root/name,record['sha256'])
                   for name,record in json.loads((tools.root/'installed.json').read_text()).items()}
    if toolchain is None and backend=='xpp':
        # X-Processor Pro mods compile with Arm GNU 13.2 (decomp/tools/mod_xpp.py), never
        # the A32 compiler, so its pinned tools are what this build depends on.
        from toolchains import arm_gnu
        gnu=arm_gnu.bin_directory(ROOT)
        if gnu is None:raise ValueError('Arm GNU 13.2.Rel1 is not installed; run decomp/toolchain/arm-gnu-13/setup.py')
        toolchain={name:toolchain_tool(gnu/('arm-none-eabi-'+name),
                             digest((gnu/('arm-none-eabi-'+name)).read_bytes()))
                   for name in ('gcc','ld','objcopy')}
    if toolchain is None and target_arch(selection['target'])=='aarch64':
        # LP64 mods compile and link with the clang and lld decomp/tools/mod_aarch64.py selects.
        from decomp.tools import mod_aarch64
        paths=dict(zip(('cc','ld'),mod_aarch64.toolchain(mod)))
        if not all(path and Path(path).is_file() for path in paths.values()):
            raise ValueError('The AArch64 mod compiler or linker is unavailable; set AARCH64_CLANG and AARCH64_LD')
        toolchain={name:toolchain_tool(path,digest(Path(path).resolve().read_bytes()))
                   for name,path in paths.items()}
    if toolchain is None:
        toolchain={name:toolchain_tool(path,digest(Path(path).read_bytes())) for name,path in
                   [('cc',mod.build.CC),('ld',mod.build.LD),('objcopy',mod.build.OBJCOPY)]}
        archive=mod_availability.toolchain_archive(mod)
        toolchain['libgcc']=toolchain_tool(archive,digest(archive.read_bytes())) if archive else None
    identity=dict(selection=selection,build_mode=build_mode,image_mode=image_mode,installable=installable,
        firmware_sha256=entry['source']['sha256'],toolchain=toolchain,files=files,
        fingerprint=input_digest(files),
        git_head=git(ROOT,'rev-parse','HEAD').strip(),
        fujimod_head=git(ROOT/'fujimod','rev-parse','HEAD').strip(),
        dirty=differs_from_head(private) or differs_from_head(public,ROOT/'fujimod'),
        build_date=mod.build_date())
    return identity

@timed
def dependencies(snapshot,captured=None,firmware_entry=None,generator_inputs=True,*,stable_runtime=False):
    """Link the read-only inputs a build reads. `generator_inputs=False` skips the
    corpus function and call tables and the stock-choice peer firmwares, which
    only the A32 generators consume."""
    # Source is copied. Large original/update/mapped inputs remain checked
    # read-only dependencies; no live tool cache tree is linked wholesale.
    def link_missing(source,destination):
        try:
            existing = destination.lstat()
        except FileNotFoundError:
            destination.symlink_to(os.path.abspath(source), target_is_directory=source.is_dir())
            return
        if stat.S_ISLNK(existing.st_mode):
            return
        if stat.S_ISDIR(existing.st_mode) and source.is_dir():
            for child in source.iterdir():link_missing(child,destination/child.name)
    for name in ('.venv','native','emulator','research','lab','repos','fujimod'):
        source=ROOT/name
        if source.exists():link_missing(source,snapshot/name)
    # Generators that verify stock contracts (lib/compositor) read the family index.
    families=ROOT/'.tools/corpus/families.sqlite'
    owned=set()
    if families.is_file():
        link_missing(families,snapshot_path(snapshot,'.tools/corpus/families.sqlite',owned))
    # X-Processor Pro mods compile with Arm GNU 13.2, which toolchains/arm_gnu.py
    # finds under the checkout's .tools; the build checks its pinned file hashes.
    from toolchains import arm_gnu
    gnu=arm_gnu.bin_directory(ROOT)
    if gnu is not None and gnu.is_relative_to(ROOT.resolve()):
        installed=gnu.parent.relative_to(ROOT.resolve())
        link_missing(gnu.parent,snapshot_path(snapshot,installed,owned))
    # The SD boot v2 stage-3 loader (tools/sd-card-loaders) compiles with the
    # pinned GCC 4.6.4 and the verified ARM runtime under the checkout's .tools.
    toolchain=ROOT/'.tools/camera-native-toolchain'
    if toolchain.is_dir():
        link_missing(toolchain,snapshot_path(snapshot,'.tools/camera-native-toolchain',owned))
    libgcc=ROOT/'.tools/arm-runtime/13.2.rel1/libgcc.a'
    if captured is None and libgcc.is_file():
        link_missing(libgcc,snapshot_path(snapshot,'.tools/arm-runtime/13.2.rel1/libgcc.a',owned))
    def firmware_inputs(source,destination):
        destination.mkdir(parents=True,exist_ok=True)
        # Inventory each directory once. Per-file exists/is_dir calls turn a
        # metadata-only refresh into thousands of disk round trips.
        existing={entry.name:entry for entry in os.scandir(destination)}
        for entry in os.scandir(source):
            path=Path(entry.path)
            output=destination/entry.name
            local=existing.get(entry.name)
            if entry.is_dir(follow_symlinks=False):
                if local is None or not local.is_symlink():firmware_inputs(path,output)
            elif path.suffix not in FIRMWARE_METADATA:
                expected=str(path.absolute())
                if local is None:
                    output.symlink_to(expected)
                elif local.is_symlink() and os.readlink(output)!=expected:
                    output.unlink()
                    output.symlink_to(expected)
    firmware_inputs(ROOT/'firmware',snapshot/'firmware')
    runtime=captured['toolchain'].get('libgcc') if captured is not None else None
    if runtime is not None:
        archive=Path(runtime['path'])
        if not archive.is_absolute():archive=ROOT/archive
        archive_bytes=archive.read_bytes() if archive.is_file() else None
        if archive_bytes is None or digest(archive_bytes)!=runtime['sha256']:
            raise ValueError('Verified ARM mod runtime changed after source capture')
        destination=snapshot_path(snapshot,'.tools/arm-runtime/13.2.rel1/libgcc.a',owned)
        if stable_runtime:
            from decomp.tools.ninja_graph import write_if_changed
            write_if_changed(destination,archive_bytes)
        else:
            shutil.copyfile(archive,destination)
            if digest(destination.read_bytes())!=runtime['sha256']:
                raise ValueError('Captured ARM mod runtime differs from source capture')
    entries=[]
    if firmware_entry is not None:entries.append(firmware_entry)
    if captured is not None and generator_inputs:
        entry_ids={entry['id'] for entry in entries}
        peer_names=(name for name in captured.get('files',{})
                    if name.startswith('decomp/firmwares/') and name.endswith('/stock-choice-inputs.json'))
        for name in peer_names:
            peer=json.loads((snapshot/name).read_bytes())['firmware_id']
            if peer not in entry_ids:
                entries.append(firmware_registry.load(peer))
                entry_ids.add(peer)
    for entry in entries:
        raw_units=entry['unpack'].get('raw_units',[])
        units=['main',*(unit['name'] for unit in raw_units),*firmware_registry.overlay_unit_names(entry)]
        def unit_directory(key,unit):
            if unit=='main':return Path(entry['paths'][key])
            raw=next((item for item in raw_units if item['name']==unit),None)
            if raw is not None:
                return Path(raw.get('paths',{}).get(key,Path(entry['paths'][key])/'raw'/unit))
            return Path(entry['paths'][key])/'overlays'/unit
        for unit in units:
            corpus_directory=unit_directory('corpus',unit)
            # Mod generators read each unit's function boundaries, call edges and cross-references
            # (the locator's incoming references fall back to xrefs.tsv without index.sqlite).
            for table in (('functions.tsv','calls.tsv','xrefs.tsv') if generator_inputs else ()):
                source=ROOT/corpus_directory/table
                if not source.is_file():
                    raise ValueError(f'Firmware corpus is missing: {source}')
                destination=snapshot/corpus_directory/table
                destination.parent.mkdir(parents=True,exist_ok=True)
                link_missing(source,destination)
            mapped_directory=unit_directory('mapped',unit)
            if not mapped_directory.parts or mapped_directory.parts[0]!='.tools':continue
            manifest_name=mapped_directory/'manifest.json'
            manifest=firmware_registry.mapped_manifest(entry,unit=unit)
            for name in [manifest_name,*(Path(section['file']) for section in manifest['sections'])]:
                source=ROOT/name
                if not source.is_file():
                    raise ValueError(f'Firmware mapped input differs from its manifest: {source}')
                destination=snapshot/name
                destination.parent.mkdir(parents=True,exist_ok=True)
                link_missing(source,destination)


def update_file(target):
    """The bundle path of the installable DAT, under the body's published update file name."""
    return 'sd-card/'+firmware_registry.load(target)['source']['filename']


def selected_manifest(target, name, required):
    """The manifest that says whether `target` builds selected mod `name`.

    A shared mod.json's `targets` often names only the bodies its own sources serve,
    while the X-Processor Pro and X-Processor 4 builder reads the mod's own package for
    the processor, or its `xpp`/`xp4` section. A mod the firmware's `required` list
    names is therefore judged as that builder resolves it. Any other mod keeps the
    shared `targets`, so a port joins a body's selection only when a person lists it."""
    path = ROOT/'decomp/mods'/name/'mod.json'
    shared = json.loads(path.read_bytes()) if path.is_file() else dict(name=name, targets=[])
    if (not required or target in shared.get('targets', (target,))
            or target_backend(target) not in ('xpp', 'xp4')):
        return shared
    from decomp.tools import mod_ninja_xpp, mod_sd_card_a7
    _, _, mod = mod_sd_card_a7.toolchain_modules()
    body = mod_sd_card_a7.body_for_target(target)
    package = mod_ninja_xpp.mod_directory(name, mod, body, target)/'mod.json'
    if not package.is_file():
        return shared
    manifest = json.loads(package.read_bytes())
    key = body.section_keys[0]
    if target in manifest.get('targets', (target,)) or key in manifest or target in manifest.get(key+'_targets', ()):
        return {field: value for field, value in manifest.items() if field != 'targets'}
    return shared


def generation_mod_manifests(target, names, *, device_selector=None):
    """Read the actual package manifests the XPP or XP4 builder selects."""
    from decomp.tools import mod_ninja_xpp, mod_sd_card_a7
    _, _, mod = mod_sd_card_a7.toolchain_modules()
    body = mod_sd_card_a7.body_for_target(target, device_selector=device_selector)
    return [json.loads((mod_ninja_xpp.mod_directory(name, mod, body, target)/'mod.json').read_bytes())
            for name in names]


def target_data(target, *, device_selector=None):
    """The build policy declared by the selected target."""
    path = (mod_sd_card_a7.target_path(target, device_selector) if device_selector is not None
            else ROOT/f'decomp/mods/targets/{target}.json')
    return json.loads(path.read_text()) if path.is_file() else {}


def built_mod_names(target, names, *, device_selector=None):
    return [manifest['name'] for manifest in generation_mod_manifests(target, names,
                                                                      device_selector=device_selector)]


def target_backend(target):
    """The target's declared builder backend, or None for the default paths."""
    if target == xe3_startup.FIRMWARE:
        return 'xpp'
    return target_data(target).get('backend')


def target_arch(target):
    """The target's declared architecture; ARM32 targets do not declare one."""
    return target_data(target).get('arch', 'arm32')


IMAGE_MODES=('sd-boot-v1-dual-boot','sd-boot-v2','loader-mods',XP4_V2,XP4_MANUAL,XP5_V2,XPP_V2,XPP_MANUAL)
# The X-Processor 4 SD boot v2 bundle's two SD cards and the files each must hold: the install
# SD card (the FFINIT without stage one, published) and the rescue SD card (the setup FFINIT and
# the stock block 0, both rebuilt from the owner's update, and a flash loader that does not need
# block 0 intact).
XP4_V2_CARDS={'sd-card':('manifest.json','ffinit.bin','ffboot.bin'),
              'rescue-sd-card':('manifest.json','ffinit.bin','ffboot.bin','FUJIMOD/SETTINGS.JSN','FUJIMOD/BLOCK0.BIN')}


def image_selection(selection,image_mode):
    """The selection an image holds. A manual SD card never holds the autostart installer: even a
    reused SD card with a saved install request must not trigger a write."""
    if image_mode not in (XP4_MANUAL, XPP_MANUAL):return selection
    return dict(selection,mods=[name for name in selection['mods'] if name!='sd-autostart'])


def latest_image_mode(target,device_selector=None):
    """The newest SD boot the body has that installs nothing in its internal memory: v2 where
    it is supported, else the v1 dual boot. An X-Processor 4 body's v2 SD card is the manual
    one, the X-E5's holds its selection in a bundle, which v1 has no room for, and an X-E3
    build names a hardware variant, which only the v1 image supports."""
    from tools import sd_boot_v2_release
    from tools.sd_boot import xp4_sd_autostart
    entry=firmware_registry.load(target)
    if sd_boot_v2_release.support(entry) is None:return 'sd-boot-v2'
    if xp4_sd_autostart.release_refusal(target) is None:return XP4_MANUAL
    if device_selector is None and sd_boot_v2_release.xpp_support(entry) is None:return XPP_V2
    if card_bundled(target,XP5_V2):return XP5_V2
    return 'sd-boot-v1-dual-boot'


def boot_files(target,image_mode):
    """The SD card boot files an image with one card manifest holds."""
    if image_mode in ('sd-boot-v2',XP4_V2,XPP_V2):return ()
    if image_mode==XPP_MANUAL:
        from tools.sd_boot.xpp_sd_boot_v2_card import FILES
        return FILES
    if image_mode==XP4_MANUAL:return ('ffinit.bin','ffboot.bin')
    if image_mode==XP5_V2:return ('marble_init.bin','FUJIMOD.BIN')
    return ('marble_init.bin','ffboot.bin') if target_arch(target)=='aarch64' else ('ffsys.bin','ffboot.bin')


def card_bundled(target,image_mode):
    """Whether the body's selection travels as an SD card bundle beside the SD boot v2 files.

    A body whose target declares a load window (the X-E5) has a resident region too small for
    its selection: FUJIMOD.BIN carries the resident SD card loader, and the selection is a
    runtime image the loader installs from the SD card (tools/sd_boot/xe5_mod_bundle.py)."""
    if image_mode!=XP5_V2:return False
    from tools.sd_boot import xe5_mod_bundle
    return xe5_mod_bundle.delivers(target)


def file_regions(manifest):
    """The compiled regions whose bytes the build writes to a file. An uninitialized
    (bulk zero) region has no file: the card carries none of its bytes."""
    return [region for region in manifest.get('regions',[]) if region.get('initialization')!='uninitialized']


def selects_automatic_start(target,image_mode):
    """Whether a bundle of this image mode adds the SD boot v2 automatic-start files to its
    SD card, as the selection tells before the build: the loader-mods image of a body whose
    selection builds `boot-setup`, the only mod that installs them. Stage 2 and stage 3
    build those files, so they are inputs of such a build."""
    return image_mode=='loader-mods' and 'boot-setup' in read_selection(target)['mods']


def automatic_start_available(availability,entry):
    """Whether a built loader-mods image adds the SD boot v2 automatic-start files to its
    SD card: `boot-setup` is built (only the X30 builds it; other bodies omit it) and this
    body supports the stage 2 that BOOT SETUP AUTOMATIC starts from the SD card."""
    from tools import sd_boot_v2_release
    return (any(row['name']=='boot-setup' and row['available'] for row in availability)
            and sd_boot_v2_release.support(entry) is None)


def checked_path(directory,name):
    path=(directory/name).resolve()
    if not path.is_relative_to(directory.resolve()):raise ValueError('Artifact escapes FujiMod bundle: '+name)
    return path


def xe3_stock_identity(device_selector):
    """The registered SD startup identity of an explicit X-E3 payload."""
    if type(device_selector) is not int or device_selector not in xe3_startup.STARTUP_IMAGES:
        raise ValueError('X-E3 SD builds require device selector 1 or 2')
    return dict(device_selector=device_selector,
                stock_ffboot_sha256=xe3_startup.STARTUP_IMAGES[device_selector][1],
                stock_ffsys_sha256=xe3_startup.HEADER_SHA256)


def verify_xe3_source(directory, record, mods, image):
    source = json.loads((directory/'sources.json').read_text())
    requested = record['xpp_stock']
    stock = xe3_stock_identity(requested['device_selector'])
    selector = stock['device_selector']
    stock_source = source.get('xpp_stock')
    if (requested != stock or not isinstance(stock_source, dict)
            or type(stock_source.get('device_selector')) is not int or stock_source != stock):
        raise ValueError('FujiMod X-E3 bundle stock SD identity differs from its registered source')
    for manifest in (mods, image):
        if (type(manifest.get('device_selector')) is not int
                or manifest['device_selector'] != selector
                or manifest.get('stock_ffboot_sha256') != stock['stock_ffboot_sha256']):
            raise ValueError('FujiMod X-E3 manifest identifies a different stock payload')
    if image.get('files', {}).get('ffsys.bin', {}).get('sha256') != stock['stock_ffsys_sha256']:
        raise ValueError('FujiMod X-E3 SD boot header differs from its registered source')
    files = source.get('files')
    if (source.get('selection') != record['selection']
            or source.get('firmware_sha256') != image['firmware_sha256']
            or mods.get('firmware_sha256') != image['firmware_sha256']
            or not isinstance(files, dict)
            or record.get('source_fingerprint') != source.get('fingerprint')
            or source.get('fingerprint') != input_digest(files)):
        raise ValueError('FujiMod X-E3 bundle differs from its captured build inputs')


@timed
def verify(directory):
    directory=Path(directory)
    if (directory/'.fujimod-workspace.json').is_file():
        _retain_output_lease(directory)
        _mark_output_used(directory)
    record=json.loads((directory/'fujimod.json').read_text())
    target=record['selection']['target'];backend=target_backend(target)
    selector = None
    if target == xe3_startup.FIRMWARE:
        if record.get('image_mode') != 'sd-boot-v1-dual-boot' or record.get('installable'):
            raise ValueError('X-E3 bundles support the verified SD boot v1 image only')
        stock = record.get('xpp_stock')
        if not isinstance(stock, dict):
            raise ValueError('FujiMod X-E3 bundle has no verified stock SD identity')
        selector = stock.get('device_selector')
        xe3_stock_identity(selector)
    required={'sources.json','README.md','mods/manifest.json','mods/mods.elf'}
    bundled=card_bundled(target,record['image_mode'])
    if bundled:
        from tools.sd_boot import xe5_mod_bundle
        required |= {'loader/manifest.json','sd-card/'+xe5_mod_bundle.CARD_PATH}
    if record['image_mode']==XP4_V2:
        required |= {card+'/'+name for card,names in XP4_V2_CARDS.items() for name in names}
    elif record['image_mode']==XPP_V2:
        required |= {'release/latest.json','loader/manifest.json',
                     'loader/ffboot.bin','loader/ffsys.bin','loader/FFAUTO.BIN',
                     'sd-card/ffboot.bin','sd-card/ffsys.bin','sd-card/FFAUTO.BIN'}
    else:
        required |= ({'sd-card.json'} if record['image_mode']=='sd-boot-v2' else
                     {'sd-card/manifest.json',*('sd-card/'+name for name in boot_files(target,record['image_mode']))})
        # A loader-mods SD card with the SD boot v2 automatic start also carries its stage 2.
        if (record['image_mode']=='loader-mods'
                and automatic_start_available(record.get('availability',()),firmware_registry.load(target))):
            required.add('sd-card/FM_EXR2.BIN')
    if record.get('schema')!=1 or not required<=record.get('artifacts',{}).keys():
        raise ValueError('FujiMod bundle artifact list is incomplete')
    update=update_file(target) if record.get('installable') else None
    update_artifacts = {update, str(Path(update).with_suffix('.json'))} if update else set()
    if not update_artifacts <= record['artifacts'].keys():
        raise ValueError('Installable FujiMod bundle omits its DAT or construction receipt')
    for name,entry in record['artifacts'].items():
        data=checked_path(directory,name).read_bytes()
        if len(data)!=entry['bytes'] or digest(data)!=entry['sha256']:raise ValueError('FujiMod artifact changed: '+name)
    mods=json.loads((directory/'mods/manifest.json').read_text())
    from tools.walkthroughs.grading import availability
    decisions=availability(mods)
    if record['availability'] != mods['availability']:
        raise ValueError('FujiMod bundle availability differs from its compiled manifest')
    referenced=[*file_regions(mods),*(s for s in mods.get('sections',{}).values() if s.get('changed'))]
    if any('mods/'+entry['file'] not in record['artifacts'] for entry in referenced):
        raise ValueError('FujiMod bundle omits a compiled artifact')
    if mods['mode']!=('runtime' if bundled else 'image') or mods['target']!=target:
        raise ValueError('FujiMod selection does not match the compiled manifest')
    if backend in ('xpp', 'xp4'):
        # The XPP generation reports every resolved library beside the mods.
        names = built_mod_names(target, record['selection']['mods'], device_selector=selector)
        if not set(names) <= set(decisions):
            raise ValueError('FujiMod selection does not match the compiled manifest')
    elif target_arch(target)=='aarch64':
        # The AArch64 image builder also decides the boot mods the selection leaves out; those rows
        # must be unavailable, so the selected mods keep their order and nothing else is compiled.
        chosen=record['selection']['mods']
        if ([name for name in decisions if name in chosen]!=chosen
                or any(decisions[name]['available'] for name in decisions if name not in chosen)
                or mods['build_mode']!=record['build_mode']):
            raise ValueError('FujiMod selection does not match the compiled manifest')
    elif list(decisions)!=record['selection']['mods'] or mods['build_mode']!=record['build_mode']:
        raise ValueError('FujiMod selection does not match the compiled manifest')
    if record['image_mode']=='sd-boot-v2':
        from tools.sd_mount_install import card_manifest as sd_manifest
        card_manifest=sd_manifest(directory,digest((directory/'sd-card.json').read_bytes()))
        if card_manifest.get('remove') != [f'FUJIMOD/SYSTEM/{firmware_registry.release_folder(target)}/B.JSN']:
            raise ValueError('SD card manifest removes the wrong system file')
        names={str(p.relative_to(directory/'sd-card')) for p in (directory/'sd-card').rglob('*') if p.is_file()}
        # The stock updater files share the export directory but are not
        # installed by the SD boot v2 manifest. Their bundle receipts are checked below.
        updater_names = {Path(name).relative_to('sd-card').as_posix() for name in update_artifacts}
        if names - updater_names != set(card_manifest['files']):
            raise ValueError('SD card manifest file list differs from tree')
        for name, expected in card_manifest['files'].items():
            if digest(checked_path(directory/'sd-card',name).read_bytes())!=expected:
                raise ValueError('SD card manifest hash differs: '+name)
            if 'sd-card/'+name not in record['artifacts']:raise ValueError('FujiMod bundle omits SD card file: '+name)
        image=None
    elif record['image_mode']==XPP_MANUAL:
        from tools.sd_boot import xpp_sd_boot_v2_card
        if record.get('installable') or 'sd-autostart' in record['selection']['mods']:
            raise ValueError('Manual XPP SD boot cannot install firmware or automatic boot')
        xpp_sd_boot_v2_card.verify_card(directory/'sd-card',target,directory/'mods/manifest.json')
        image=None
    elif record['image_mode']==XP4_MANUAL:
        verify_xp4_manual(directory/'sd-card',target)
        if 'sd-autostart' in record['selection']['mods'] or decisions.get('sd-autostart',{}).get('available'):
            raise ValueError('Manual SD boot must not include the autostart installer')
        image=None
    elif record['image_mode']==XP4_V2:
        verify_xp4_v2(directory,target)
        image=None
    elif record['image_mode']==XPP_V2:
        verify_xpp_v2(directory,target)
        image=None
    elif backend=='xpp':
        image=json.loads((directory/'sd-card/manifest.json').read_text())
        if (image.get('schema')!='xpp-mod-card-v1' or image.get('firmware_id')!=target
                or image.get('firmware_sha256')!=firmware_registry.load(target)['source']['sha256']):
            raise ValueError('FujiMod XPP card differs from its bundle')
        for name in ('ffsys.bin','ffboot.bin'):
            if digest((directory/'sd-card'/name).read_bytes())!=image['files'][name]['sha256']:
                raise ValueError('FujiMod boot file differs from its image manifest')
        if image.get('ram_mods',{}).get('manifest_sha256')!=digest((directory/'mods/manifest.json').read_bytes()):
            raise ValueError('FujiMod XPP image does not identify this mod build')
        if selector is not None:
            verify_xe3_source(directory, record, mods, image)
        image=None
    elif target_arch(target)=='aarch64':
        from tools.sd_boot.xp5_mods import SCHEMA, SCHEMA_V2
        image=json.loads((directory/'sd-card/manifest.json').read_text())
        schema=SCHEMA_V2 if record['image_mode']==XP5_V2 else SCHEMA
        # An SD boot v2 SD card carries no firmware image, so no update file joins it.
        if (record['image_mode']==XP5_V2
                and {p.relative_to(directory/'sd-card').as_posix() for p in (directory/'sd-card').rglob('*') if p.is_file()}
                != {'manifest.json',*boot_files(target,XP5_V2),*([xe5_mod_bundle.CARD_PATH] if bundled else [])}):
            raise ValueError('FujiMod SD boot v2 SD card holds other than its boot files')
        if (image.get('schema')!=schema or image['card']['mode']!=record['image_mode']
                or image['firmware']!=target):
            raise ValueError('FujiMod XP5 image mode/target differs from its bundle')
        for name in boot_files(target,record['image_mode']):
            if digest((directory/'sd-card'/name).read_bytes())!=image['files'][name]['sha256']:
                raise ValueError('FujiMod boot file differs from its image manifest')
        resident=json.loads((directory/'loader/manifest.json').read_text()) if bundled else mods
        if image['mods']['manifest_sha256']!=digest((directory/('loader' if bundled else 'mods')/'manifest.json').read_bytes()):
            raise ValueError('FujiMod image does not identify this mod build')
        if bundled:
            # The SD card bundle is the file the build's own packer makes from the verified runtime image.
            packed=xe5_mod_bundle.pack(directory/'mods')
            if (image.get('bundle',{}).get('manifest_sha256')!=digest((directory/'mods/manifest.json').read_bytes())
                    or image['bundle'].get('path')!=xe5_mod_bundle.CARD_PATH or image['bundle'].get('sha256')!=digest(packed)
                    or (directory/'sd-card'/xe5_mod_bundle.CARD_PATH).read_bytes()!=packed):
                raise ValueError('FujiMod SD card bundle differs from this mod build')
        elif 'bundle' in image:
            raise ValueError('FujiMod image names an SD card bundle its body does not take')
        if record['image_mode']==XP5_V2:
            from tools.sd_boot.xp5_mods import check_flash_free
            check_flash_free(resident)
    else:
        image=json.loads((directory/'sd-card/manifest.json').read_text())
        if image['card']['mode']!=record['image_mode'] or image['firmware']!=record['selection']['target']:
            raise ValueError('FujiMod image mode/target differs from its bundle')
        for name in ('ffsys.bin','ffboot.bin'):
            if digest((directory/'sd-card'/name).read_bytes())!=image['files'][name]['sha256']:
                raise ValueError('FujiMod boot file differs from its image manifest')
        if image.get('mods',{}).get('manifest_sha256')!=digest((directory/'mods/manifest.json').read_bytes()):
            raise ValueError('FujiMod image does not identify this mod build')
    if record.get('installable'):
        from tools.firmware_update import validate_container
        data=(directory/update).read_bytes()
        receipt=json.loads((directory/update).with_suffix('.json').read_text())
        entry=firmware_registry.load(mods['target'])
        validate_container(data,firmware_registry.source_path(entry).read_bytes())
        if (receipt['sha256']!=digest(data) or receipt['bytes']!=len(data)
                or receipt['source_sha256']!=entry['source']['sha256']
                or receipt['mods_manifest_sha256']!=digest((directory/'mods/manifest.json').read_bytes())):
            raise ValueError('Installable DAT receipt differs from this mod build')
    # Progress stages describe SD boot v1 construction.
    if image is not None and record['image_mode']!=XP5_V2 and records_progress():
        record_progress(directory, record, mods, image)
    return record


def verify_xpp_v2(directory,target):
    """The release store, loader and first-install SD card of an X-Processor Pro SD boot v2 bundle."""
    from tools import sd_boot_v2_release
    entry=firmware_registry.load(target)
    boot_files,patch_capacity=sd_boot_v2_release.xpp_boot_files(entry,directory/'loader')
    release=directory/'release'
    manifest_path=release/'latest.json'
    try:
        document=json.loads(manifest_path.read_text())
    except (OSError,json.JSONDecodeError) as error:
        raise ValueError(f'{manifest_path}: cannot read release manifest: {error}') from error
    version=document.get('version')
    sd_boot_v2_release.validate_version(version)
    fs=document.get('fs')
    if not isinstance(fs,dict) or '/firmware.patch' not in fs:
        raise ValueError(f'{manifest_path}: expected a firmware patch release')
    files=[]
    for path,value in fs.items():
        if not isinstance(value,dict) or not isinstance(value.get('sha256'),str):
            raise ValueError(f'{manifest_path}: entry for {path!r} has no SHA-256')
        files.append((path,release/sd_boot_v2_release.store_name(value['sha256'])))
    manifest=sd_boot_v2_release.validate_release(
        release,firmware_registry.release_identity(target),version,files)
    if manifest['fs']['/firmware.patch']['size']>patch_capacity:
        raise ValueError(f'{manifest_path}: firmware patch exceeds the loader capacity')
    sd_boot_v2_release.check_card_tree(directory/'sd-card',boot_files,manifest)


def verify_xp4_manual(sd_card,target):
    """Only the two root files travel to a manual SD card. No settings or rescue payload."""
    names=boot_files(target,XP4_MANUAL)
    # The loader builder keeps its two debug ELFs beside the SD card payload.
    # They are local build evidence, never mounted or published.
    files={path.relative_to(sd_card).as_posix() for path in sd_card.rglob('*') if path.is_file()}
    if files-{'debug/stage.elf','debug/resident.elf'}!={'manifest.json',*names}:
        raise ValueError(f'{target}: unexpected manual SD card contents')
    manifest=json.loads((sd_card/'manifest.json').read_text())
    if (manifest.get('schema')!='xp4-flash-loader-card-v1' or manifest.get('firmware_id')!=target
            or manifest.get('firmware_sha256')!=firmware_registry.load(target)['source']['sha256']
            or manifest.get('variant')!='mods' or manifest.get('ffinit')!='flash'
            or manifest.get('identity_skipped') or manifest.get('rescue')):
        raise ValueError(f'{target}: expected a manual flash loader with full firmware identity checks')
    for name in names:
        if digest((sd_card/name).read_bytes())!=manifest['files'][name]['sha256']:
            raise ValueError(f'{target}: manual SD card loader differs from its manifest: {name}')


def has_boot_setup_row(mods):
    """Whether an X-Processor 4 mod build can show BOOT SETUP: the sd-autostart request it calls and the row's label.
    Each menu that has the row compiles that label in (focalized-ui, sd-autostart/xt4/boot_setup.c)."""
    symbols=json.loads((mods/'manifest.json').read_text()).get('symbols',{})
    return 'SdAutostart_request' in symbols and b'BOOT SETUP\0' in (mods/'mods.elf').read_bytes()


def verify_xp4_v2(directory,target):
    """The install and rescue SD cards of an X-Processor 4 SD boot v2 bundle: this firmware's
    flash-loader cards, the FFINIT each needs, no setting on the install SD card, the restore on the
    rescue SD card, whose flash loader skips block 0's identity, and mods with the BOOT SETUP row."""
    entry=firmware_registry.load(target)
    cards={}
    for card in XP4_V2_CARDS:
        manifest=json.loads((directory/card/'manifest.json').read_text())
        if (manifest.get('schema')!='xp4-flash-loader-card-v1' or manifest.get('firmware_id')!=target
                or manifest.get('firmware_sha256')!=entry['source']['sha256'] or manifest.get('variant')!='mods'):
            raise ValueError(f'FujiMod {card} is not a flash-loader card of {target}')
        for name in ('ffinit.bin','ffboot.bin'):
            if digest((directory/card/name).read_bytes())!=manifest['files'][name]['sha256']:
                raise ValueError(f'FujiMod {card} boot file differs from its manifest: {name}')
        cards[card]=manifest
    if (directory/'sd-card/FUJIMOD').exists():
        raise ValueError('FujiMod install SD card must not hold settings: the owner chooses the SD autostart in BOOT SETUP')
    if json.loads((directory/'rescue-sd-card/FUJIMOD/SETTINGS.JSN').read_text())!={'sd_autostart':{'restore':True}}:
        raise ValueError('FujiMod rescue SD card must restore block 0 and nothing else')
    if not has_boot_setup_row(directory/'mods'):
        raise ValueError(f'{target}: these mods have no FUJIMOD SET-UP > BOOT SETUP row, so nobody could install or '
                         'remove the SD autostart; an X-Processor 4 SD boot v2 release needs the menu mod that shows it')
    if cards['sd-card'].get('ffinit')!='flash' or cards['rescue-sd-card'].get('ffinit')=='flash':
        raise ValueError('FujiMod install SD card must run stage one from flash, the rescue SD card its own')
    from tools.sd_boot import xp4_mods
    if (cards['sd-card'].get('identity_skipped')
            or cards['rescue-sd-card'].get('identity_skipped')!=list(xp4_mods.RESCUE_SKIPS_IDENTITY)):
        raise ValueError('FujiMod install SD card must check all of block 0, the rescue SD card skip its header')
    block=(directory/'rescue-sd-card/FUJIMOD/BLOCK0.BIN').read_bytes()
    if cards['rescue-sd-card'].get('rescue',{}).get('sha256')!=digest(block):
        raise ValueError('FujiMod rescue SD card block file differs from its manifest')


def records_progress():
    """Tracked firmware/*/progress records change only on request, so an
    ordinary build leaves the checkout clean (tools/walkthroughs/evidence.py)."""
    return os.environ.get('FUJIMOD_EVIDENCE', '').strip().lower() == 'full'


def record_progress(directory, bundle, mods, image):
    """Verified bundles qualify construction using the sources actually compiled."""
    from tools.bringup import progress
    entry=firmware_registry.load(mods['target'])
    source=json.loads((directory/'sources.json').read_text())
    if (mods['firmware_sha256']!=entry['source']['sha256']
            or image['firmware_sha256']!=entry['source']['sha256']
            or source['firmware_sha256']!=entry['source']['sha256']
            or source['selection']!=bundle['selection']):
        raise ValueError('FujiMod construction firmware/source identity mismatch')
    for stage in ('mod-target', 'mod-build', 'sd-boot-v1-fujimod-built',
                  *(('firmware-update-fujimod-built',) if bundle.get('installable') else ())):
        # mod-target's compiled requirements are the shared X70 table, so a
        # bundle of another body cannot supply them from its own input map.
        captured = None if stage == 'mod-target' and mods['target'] != 'x70-110' else source['files']
        progress.record(entry,stage,'pass',source='tools.build_fujimod.verify',captured=captured)


def owner_guide(selection,build_mode,image_mode,availability,installable=False):
    update=Path(update_file(selection['target'])).name
    disabled=[m for m in availability if not m['available']]
    return ('# FujiMod — '+selection['target']+'\n\n'+
        f'Build mode: {build_mode}. Image: {image_mode}.\n\n'+
        ('Copy everything in sd-card/, keeping the FUJIMOD folder, to a FAT32 MBR SD card. '
         'Button start (command-dial center + VIEW MODE) works as before. '
         'FUJIMOD > BOOT SETUP > AUTOMATIC backs up internal memory to the SD card and makes FujiMod '
         'start without buttons; MANUAL undoes it. Without the SD card the camera starts stock.\n\n'
         if image_mode=='loader-mods'
         and automatic_start_available(availability,firmware_registry.load(selection['target'])) else
         'Copy sd-card/marble_init.bin and sd-card/FUJIMOD.BIN to a FAT32 SD card root'
         +(', and sd-card/FFDB/XE5MOD.BIN into its FFDB folder. Never copy a .DAT file. '
           if card_bundled(selection['target'],image_mode) else '. ')+
         'Start with the body’s SD-boot buttons held; without them the camera starts stock. '
         'The SD card holds no firmware image and nothing writes internal flash.\n\n'
         if image_mode==XP5_V2 else
         'Copy sd-card/ffinit.bin and sd-card/ffboot.bin to the root of a FAT32 SD card. '
         'Hold the camera’s SD boot buttons while turning it on.\n\n'
         if image_mode==XP4_MANUAL else
         'Copy everything in sd-card/ to the root of a FAT32 SD card. '
         'Hold the camera’s SD boot buttons while turning it on.\n\n'
         if image_mode in ('sd-boot-v2',XPP_V2) else
         'Copy ffboot.bin, ffsys.bin and FMPATCH.BIN from sd-card/ to the root of a clean MBR FAT32 card. '
         'Hold the SD boot buttons for your model when turning it on. '
         'This manual loader applies the patch in RAM and includes no automatic boot installer.\n\n'
         if image_mode==XPP_MANUAL else
         'Copy sd-card/ffsys.bin and sd-card/ffboot.bin to a FAT card root. '
         'Use the body’s SD-boot power-on input; this build does not determine that input.\n\n')+
        ('**Do not share this SD card.** Its boot file holds your camera\'s whole firmware, which is '
         'Fujifilm\'s.\n\n' if image_mode=='sd-boot-v1-dual-boot' else '')+
        'The card image runs with ordinary internal settings/calibration/storage paths.\n\n'+
        (update+' installs through the stock firmware-update prompts. '
         'Qualify this exact DAT with the update/reboot emulator test before flashing a camera.\n\n' if installable else '')+
        'Mod availability and reasons are recorded in mods/manifest.json. '
        'Unavailable mods remain failing walkthrough cells. No walkthrough or camera qualification is implied.\n\n'+
        ''.join('- '+f['name']+': '+'; '.join(r['message'] for r in f['reasons'])+'\n' for f in disabled))


def unavailable_mods(selection,availability, *, device_selector=None):
    """Selected mods the builder left out, in selection order."""
    rows={row['name']:row for row in availability}
    names = selection['mods']
    target = selection['target']
    compiled = (built_mod_names(target, names, device_selector=device_selector)
                if target_backend(target) in ('xpp', 'xp4') else names)
    return [dict(rows[owner], name=name) for name, owner in zip(names, compiled, strict=True)
            if owner in rows and not rows[owner]['available']]


def region_refusal(selection,error):
    """The selection's own refusal when its image overflows every qualified region."""
    text=str(error)
    if not text.startswith('No qualified target region fits'):return error
    overflows=[line.split(': ',1)[-1] for line in text.splitlines() if 'region overflow' in line]
    return RuntimeError(f'The FujiMod selection for {selection["target"]} does not fit its mod region ('
                        +'; '.join(overflows or [text])+'); select fewer mods for this body')



def compile_failures(row,rows,unbuilt):
    """The compile errors that left out one mod: its own, its libraries' and those of the mods it requires.

    A required mod on the `unbuilt` list is known not to build yet, so it does not count."""
    failures=[]
    pending,seen=[row],{row['name']}
    while pending:
        for reason in pending.pop()['reasons']:
            owner=reason.get('owner')
            if reason['kind']=='compile':
                failures.append(reason['message'])
            elif reason['kind']=='dependency' and owner in rows and owner not in seen|unbuilt:
                seen.add(owner)
                pending.append(rows[owner])
    return failures


def check_availability(selection,availability, *, device_selector=None):
    """Refuse a build that left out a mod on the current firmware's `required` list, or one that does not compile.

    Every listed mod must build, whatever the reason it is unavailable. A
    selected mod whose source, or a source it needs, does not compile refuses
    the build unless the firmware's `unbuilt` list names it. Other selected
    mods the build left out are returned so the caller reports them.
    A call to a function declared with `attribute error` is a mistake in the
    mod on every body, not a body it is not ported to: it stops the build."""
    missing=unavailable_mods(selection,availability,device_selector=device_selector)
    wrong=[row for row in missing if any('declared with attribute error' in r['message'] for r in row['reasons'])]
    if wrong:
        raise RuntimeError(f'FujiMod build for {selection["target"]} found a mod whose source is wrong:\n'+''.join(
            '  '+row['name']+': '+'; '.join(r['message'] for r in row['reasons'])+'\n' for row in wrong))
    unbuilt=set(selection.get('unbuilt',{}).get(selection['target'],[]))
    rows={row['name']:row for row in availability}
    broken=[(row['name'],failures) for row in missing if row['name'] not in unbuilt
            and (failures:=compile_failures(row,rows,unbuilt))]
    if broken:
        raise RuntimeError(f'FujiMod build for {selection["target"]} has mods that do not compile:\n'+''.join(
            f'  {name}: '+'; '.join(failures)+'\n' for name,failures in broken)
            +"Fix each one. A mod not ported to this body yet belongs on its unbuilt list in "
             'decomp/mods/fujimod.json.')
    required=set(selection.get('required',{}).get(selection['target'],[]))&set(selection['mods'])
    refused=[row for row in missing if row['name'] in required]
    if refused:
        raise RuntimeError(f'FujiMod build for {selection["target"]} left out required mods:\n'+''.join(
            '  '+row['name']+': '+'; '.join(r['message'] for r in row['reasons'])+'\n' for row in refused))
    return missing


def unlisted_mods(selection):
    """The selected mods a firmware's `required` list leaves out, in selection order.

    `selection` already leaves out the firmware's `omitted` mods. A firmware
    with no `required` list has no shipping set to compare with."""
    spec=json.loads(selection_path().read_bytes())
    required=spec.get('required',{})
    if selection['target'] not in required:return []
    # camera_test mods are development tools, never part of the shipping set.
    listed={*required[selection['target']],*spec.get('camera_test',())}
    return [name for name in selection['mods'] if name not in listed]


def check_required_mods(selection,availability):
    """Refuse a release that would ship a mod its firmware's `required` list leaves out.

    `required` is the body's hand-kept shipping set: once a selected mod builds
    for a firmware, a person adds it to that firmware's list or omits it with a
    reason. The build only checks; it never writes the shared selection. A
    firmware with no `required` list is not checked."""
    available={row['name'] for row in availability if row['available']}
    missing=[name for name in unlisted_mods(selection) if name in available]
    if missing:
        raise ValueError(f"{selection['target']} builds {', '.join(missing)} but its required list in "
                         f"{selection_path().relative_to(ROOT)} leaves them out: add each to required, "
                         'or to omitted with a reason')


def check_every_mod_is_listed(selection):
    """Refuse a selected mod that the firmware's lists say nothing about, without a build.

    Only compiling and linking a mod decides whether it builds for a firmware,
    so `unbuilt` records the ones that do not yet. A mod in none of `required`,
    `omitted` and `unbuilt` would first fail in the release build."""
    unbuilt=json.loads(selection_path().read_bytes()).get('unbuilt',{}).get(selection['target'],())
    missing=[name for name in unlisted_mods(selection) if name not in unbuilt]
    if missing:
        raise ValueError(f"{selection['target']} selects {', '.join(missing)} but "
                         f"{selection_path().relative_to(ROOT)} does not say whether they ship there: add each "
                         'to required, to omitted with a reason, or to unbuilt while it does not build')


def build_metadata(source, version=None, builder=None):
    metadata = dict(FUJIMOD_SHA=source['git_head'][:7], FUJIMOD_DATE=source['build_date'],
                    FUJIMOD_COMMIT=source['git_head'], FUJIMOD_DIRTY=str(int(source['dirty'])))
    if version is not None:
        metadata['FUJIMOD_VERSION'] = version
    metadata[community.BUILDER_ENV] = builder or ''
    return metadata


def checked_checkout_environment():
    """Share checkout discovery with build processes rooted in this checkout."""
    if mod_ninja.mod.ROOT != ROOT:
        return {}
    build = mod_ninja.mod.build
    if build.repository_root(required=False) == ROOT:
        return {build.BUILD_CHECKOUT_ENV: str(ROOT)}
    return {}


def compile_image(selection, mode, metadata, *, device_selector=None, stock_card=None,
                  checkout_environment=None):
    """Return Ninja's verified linked image with the specified build metadata."""
    if checkout_environment is None:
        checkout_environment = checked_checkout_environment()
    environment = dict(metadata, **checkout_environment)
    previous = {name: os.environ.get(name) for name in environment}
    os.environ.update(environment)
    try:
        size_policy = mode == 'release' and mod_sd_card_a7.release_arm_size_policy(
            target_data(selection['target'], device_selector=device_selector))
        return mod_ninja.build(mod_ninja.Request(
            tuple(selection['mods']), target=selection['target'], mode='image',
            build_mode=mode, require_all=False, in_place=False, options=request_options(selection),
            xpp_thumb=size_policy, xpp_arm_size_policy=size_policy,
            device_selector=device_selector, stock_card=stock_card))
    except mod_ninja.mod.ModError as error:
        raise region_refusal(selection, error) from error
    finally:
        for name, value in previous.items():
            if value is None:
                os.environ.pop(name, None)
            else:
                os.environ[name] = value


def compile_card_bundle(selection, mode, metadata, nonce, *, checkout_environment=None):
    """A card-bundle body's two verified builds: the selection as the runtime image at the top
    of the load window, and the resident SD card loader as the image FUJIMOD.BIN carries.

    `nonce` is the runtime image's lease nonce; the default one hashes the checkout path."""
    from tools.sd_boot import xe5_card_build, xe5_mod_bundle
    if checkout_environment is None:
        checkout_environment = checked_checkout_environment()
    environment = dict(metadata, **checkout_environment)
    previous = {name: os.environ.get(name) for name in environment}
    os.environ.update(environment)
    target = selection['target']
    try:
        resident = target_data(target)['resident_region']
        generation, _ = xe5_card_build.build_top(
            selection['mods'], target=target, nonce=nonce, build_mode=mode, require_all=False,
            in_place=False, options=request_options(selection))
        loader = mod_ninja.build(mod_ninja.Request(
            (xe5_mod_bundle.LOADER,), target=target, mode='image', build_mode=mode, in_place=False,
            region=(int(resident['address'], 16), int(resident['size'], 16))))
        return generation, loader
    except mod_ninja.mod.ModError as error:
        raise region_refusal(selection, error) from error
    finally:
        for name, value in previous.items():
            if value is None:
                os.environ.pop(name, None)
            else:
                os.environ[name] = value


def linked_release_image(target):
    """Build the verified release selection for tools that consume the image."""
    from tools.walkthroughs.__main__ import require_end_user_build
    from tools.workspace import preflight

    preflight.require([target])
    selection = read_selection(target)
    source = source_fingerprint(selection, image_mode='sd-boot-v2')
    generation = compile_image(selection, 'release', build_metadata(source))
    manifest = json.loads((generation/'manifest.json').read_bytes())
    require_end_user_build(manifest, selection)
    check_availability(selection, manifest['availability'])
    return generation, source['git_head']


def checked_xpp_stock_card(target, device_selector, stock_card, *,
                           image_mode='sd-boot-v1-dual-boot', installable=False, debug=False):
    from tools.sd_boot.xpp_mods import check_stock_selection

    check_stock_selection(target, device_selector, stock_card)
    if device_selector is None:
        return None, None
    if image_mode != 'sd-boot-v1-dual-boot' or installable or debug:
        raise ValueError('X-E3 bundles support release SD boot v1 images only')
    directory = stock_card and Path(stock_card).resolve()
    xe3_startup.read_card(device_selector, directory)
    return xe3_stock_identity(device_selector), directory


def default_bundle_output(target, mode, device_selector):
    output = ROOT/'out/firmware'/target
    if device_selector is not None:
        output /= f'device-{device_selector}'
    return output/mode


def checked_bundle_options(target, *, image_mode, installable=False, debug=False, device_selector=None, stock_card=None):
    """Validate the image request and resolve stock inputs before creating any build output."""
    if image_mode not in IMAGE_MODES:raise ValueError('Unknown FujiMod image mode')
    if image_mode==XPP_MANUAL:
        from tools.sd_boot import xpp_sd_boot_v2_card
        refusal=xpp_sd_boot_v2_card.support(target)
        if refusal:raise ValueError(refusal)
    if image_mode==XPP_V2:
        from tools import sd_boot_v2_release
        refusal=sd_boot_v2_release.xpp_support(firmware_registry.load(target))
        if refusal:raise ValueError(refusal)
    stock, stock_card = checked_xpp_stock_card(target, device_selector, stock_card,
                                              image_mode=image_mode, installable=installable, debug=debug)
    if image_mode in (XP4_MANUAL, XPP_MANUAL) and installable:
        raise ValueError('Manual SD boot cannot include an installable image')
    if image_mode in (XP4_V2,XP4_MANUAL):
        from tools.sd_boot import xp4_sd_autostart
        refusal=xp4_sd_autostart.release_refusal(target)
        if refusal:raise ValueError(refusal)
    if image_mode=='sd-boot-v2':
        from tools import sd_boot_v2_release
        refusal=sd_boot_v2_release.support(firmware_registry.load(target))
        if refusal:raise ValueError(refusal)
    if image_mode==XP5_V2:
        from tools.bringup import xp5_sd_boot_v2_catalog
        xp5_sd_boot_v2_catalog.load(target)
    if target_arch(target)=='aarch64' and (image_mode not in ('sd-boot-v1-dual-boot',XP5_V2) or installable):
        raise ValueError('AArch64 FujiMod bundles build the SD boot v1 dual-boot or SD boot v2 image only; '
                         'no firmware-update packaging policy exists for XP5')
    return stock, stock_card


def build(target,output=None,debug=False,*,image_mode='sd-boot-v1-dual-boot',installable=False,
          version=None,profile=None,camera_test=False,check_required=False,device_selector=None,stock_card=None,subset=None,
          builder=None,leave_out=()):
    if builder is not None:community.validate_login(builder)
    stock, stock_card = checked_bundle_options(target, image_mode=image_mode, installable=installable,
                                              debug=debug, device_selector=device_selector, stock_card=stock_card)
    mode='debug' if debug else 'release'
    output=Path(output or default_bundle_output(target,mode,device_selector)).resolve()
    if output==ROOT.resolve() or not output.is_relative_to(ROOT.resolve()) or subprocess.run(
            ['git','check-ignore','-q',str(output)],cwd=ROOT).returncode:
        raise ValueError('FujiMod outputs belong in an ignored build directory')
    previous=_OUTPUT_LEASES.pop(output,None)
    if previous is not None:previous.close()
    output_lock=_output_lock(output,exclusive=True)
    _ACTIVE_OUTPUT_BUILDS.add(output)
    try:
        with checked_inputs.build_session(), build_progress.session(ROOT, f"{target} {mode} bundle"):
            build_progress.phase("Capturing build inputs")
            result=_build(target,output,mode,image_mode,installable,version,profile,camera_test,check_required,
                          stock=stock, stock_card=stock_card, subset=subset, builder=builder, leave_out=leave_out)
        _mark_output_used(output)
        fcntl.flock(output_lock,fcntl.LOCK_SH)
        _OUTPUT_LEASES[output]=output_lock
        output_lock=None
        return result
    finally:
        _ACTIVE_OUTPUT_BUILDS.discard(output)
        if output_lock is not None:output_lock.close()


def _build(target,output,mode,image_mode,installable,version=None,profile=None,camera_test=False,check_required=False,
           *,stock=None,stock_card=None,subset=None,builder=None,leave_out=()):
    output.parent.mkdir(parents=True,exist_ok=True)
    firmware_entry=firmware_registry.load(target)
    selector = stock['device_selector'] if stock is not None else None
    selection=read_selection(target,firmware_entry=firmware_entry,profile=profile,camera_test=camera_test,
                             device_selector=selector,subset=subset,leave_out=leave_out)
    selection=image_selection(selection,image_mode)
    if builder is not None:selection=community.selection(selection,builder)
    workspace_marker=output/'.fujimod-workspace.json'
    workspace_identity=dict(version=1,target=target)
    if selector is not None:
        workspace_identity['device_selector'] = selector
    try:
        marker = json.loads(workspace_marker.read_text())
    except (OSError,ValueError):
        marker = {}
    owned = marker == workspace_identity
    if selector is not None and (not isinstance(marker, dict) or type(marker.get('device_selector')) is not int):
        owned = False
    selected_workspace = isinstance(marker, dict) and 'device_selector' in marker
    if (output.exists() and any(output.iterdir()) and not owned
            and (stock is not None or selected_workspace or not (output/'sources.json').is_file())):
        raise ValueError('Output directory belongs to another task')
    output.mkdir(parents=True,exist_ok=True)
    workspace_marker.write_text(json.dumps(workspace_identity)+'\n')
    for child in output.iterdir():
        if child==workspace_marker:continue
        if child.is_dir() and not child.is_symlink():shutil.rmtree(child)
        else:child.unlink()

    source=source_fingerprint(selection,mode,image_mode,installable,firmware_entry=firmware_entry)
    if stock is not None:
        source['xpp_stock'] = stock
    (output/'sources.json').write_text(json.dumps(source,indent=2)+'\n')
    metadata=build_metadata(source,version,builder)
    checkout_environment = checked_checkout_environment()
    identity=checked_inputs.child_environment(dict(os.environ, **metadata, **checkout_environment))
    build_log=output/'build.log'
    with build_log.open('w') as log, redirect_stdout(log), redirect_stderr(log):
        build_progress.phase("Building mods")
        bundled=card_bundled(target,image_mode)
        if bundled:
            generation,loader=compile_card_bundle(selection,mode,metadata,int(source['fingerprint'][:8],16) or 1,
                                                  checkout_environment=checkout_environment)
        else:
            generation=compile_image(selection,mode,metadata,device_selector=selector,stock_card=stock_card,
                                     checkout_environment=checkout_environment)
        # Construction progress is firmware-wide. A single selected payload
        # cannot qualify the two X-E3 variants.
        if (selector is None and records_progress() and mode=='release' and profile is None and not camera_test
                and subset is None and not leave_out and not bundled):
            from tools.bringup import progress
            from tools.walkthroughs.grading import availability

            manifest=json.loads((generation/'manifest.json').read_text())

            if (manifest['target']!=target or manifest['mode']!='image'
                    or manifest['firmware_sha256']!=source['firmware_sha256']):
                raise ValueError('FujiMod mod image differs from its build inputs')
            decisions=availability(manifest)
            names=(built_mod_names(target,selection['mods']) if target_backend(target) in ('xpp','xp4')
                   else selection['mods'])
            built=[name for name,compiled in zip(selection['mods'],names,strict=True)
                   if decisions[compiled]['available']]
            progress.record_mod_build(firmware_entry,built,source)
        source_inputs = generation / 'source-inputs.json'
        if mode == 'release' and image_mode == 'sd-boot-v2':
            from tools.web_service.camera_source_licenses import CameraLicenses

            licenses = CameraLicenses(ROOT, Path(mod_ninja.mod.build.CC))
            licenses.add_receipt(json.loads(source_inputs.read_text()))
            licenses.add_boot_inputs()
            licenses.components()
        mods_output=clone_generation(generation,output/'mods-export')
        manifest=json.loads((mods_output/'manifest.json').read_text())
        missing=check_availability(selection,manifest['availability'],device_selector=selector)
        if selector is None and check_required and mode=='release' and not selection.get('profile') and subset is None:
            check_required_mods(selection,manifest['availability'])
        build_progress.phase("Packaging SD card image")
        if image_mode==XPP_MANUAL:
            from tools.sd_boot import xpp_sd_boot_v2_card
            xpp_sd_boot_v2_card.compose_card(target,mods_output,output/'sd-card')
        elif image_mode==XPP_V2:
            from toolchains import arm_gnu
            from tools import sd_boot_v2_release
            from tools.sd_boot import xpp_sd_boot_v2_loader

            build_progress.phase("Building X-Processor Pro SD boot v2 loader")
            toolchain=arm_gnu.bin_directory(ROOT)
            if toolchain is None:
                raise ValueError('Arm GNU 13.2.Rel1 is not installed; run decomp/toolchain/arm-gnu-13/setup.py')
            loader=output/'loader'
            loader_build=output/'loader-build'
            try:
                boot_files,loader_manifest=xpp_sd_boot_v2_loader.build(
                    target,toolchain=toolchain,release_store=True,autostart=True,
                    root=loader_build)
                loader.mkdir(parents=True,exist_ok=True)
                for name,data in boot_files.items():
                    (loader/name).write_bytes(data)
                (loader/'manifest.json').write_text(json.dumps(loader_manifest,indent=2)+'\n')
            finally:
                shutil.rmtree(loader_build,ignore_errors=True)
            build_progress.phase("Packaging X-Processor Pro SD boot v2 release")
            from tools.release import version as release_versions
            release_version=version or release_versions.current()
            sd_boot_v2_release.build(target,release_version,output/'release',output/'sd-card',
                                     mod_image=mods_output,xpp_loader=loader)
        elif target_backend(target)=='xpp':
            from tools.sd_boot import xpp_mods
            xpp_mods.compose_card(target,str(mods_output),output/'sd-card',
                                  device_selector=selector,stock_card=stock_card)
        elif target_arch(target)=='aarch64':
            image=[sys.executable,'-m','tools.sd_boot.xp5_mods',target,'--mods',str(mods_output),
                   '--output',str(output/'sd-card'),*(['--v2'] if image_mode==XP5_V2 else [])]
            if bundled:
                # FUJIMOD.BIN carries the resident loader; the selection is the SD card bundle it installs.
                image[image.index('--mods')+1]=str(clone_generation(loader,output/'loader'))
                image+=['--card-bundle',str(mods_output)]
            process=subprocess.run(image,cwd=ROOT,env=identity,stdout=log,stderr=subprocess.STDOUT)
            if process.returncode:raise RuntimeError('FujiMod XP5 image construction failed; see '+str(build_log))
        elif image_mode in (XP4_V2,XP4_MANUAL):
            sd_cards=(('sd-card',['--ffinit','flash']),) if image_mode==XP4_MANUAL else (
                ('sd-card',['--ffinit','flash']),
                ('rescue-sd-card',['--sd-autostart','rescue']))
            for card,options in sd_cards:
                image=[sys.executable,'-m','tools.sd_boot.xp4_mods','card',target,str(mods_output),str(output/card),
                       '--variant','production','--packing','packed',*options]
                process=build_process.run(image,cwd=ROOT,env=identity,stdout=log,stderr=subprocess.STDOUT)
                if process.returncode:raise RuntimeError('FujiMod XP4 SD card construction failed; see '+str(build_log))
        elif image_mode=='sd-boot-v2':
            from tools.sd_v2_ninja import package

            # A generation is stored under a per-publication name. The bundle's
            # own clone names the same files, so the package rule and its key
            # read the same paths in every checkout.
            package(target, output, mods_output, version=version,
                    source_fingerprint=source['fingerprint'], environment=identity)
        else:
            image=[sys.executable,'-m','tools.sd_boot.card',target,'--mode',image_mode,
                   '--mods',str(mods_output),'--output',str(output/'sd-card')]
            process=build_process.run(image,cwd=ROOT,env=identity,stdout=log,stderr=subprocess.STDOUT)
            if process.returncode:raise RuntimeError('FujiMod image construction failed; see '+str(build_log))
            if image_mode=='loader-mods' and automatic_start_available(manifest['availability'],firmware_entry):
                # The SD boot v2 automatic start joins the loader-mods image in the same SD card;
                # its release and startup files are intermediates and stay out of the bundle.
                build_progress.phase("Packaging SD boot v2 automatic start")
                scratch=output/'sd-boot-v2-automatic-start'
                image=[sys.executable,'-m','tools.sd_v2_build',target,str(scratch),str(mods_output),
                       '--automatic-start',str(output/'sd-card')]
                if version is not None:image += ['--version',version]
                try:
                    process=build_process.run(image,cwd=ROOT,env=identity,stdout=log,stderr=subprocess.STDOUT)
                finally:
                    shutil.rmtree(scratch,ignore_errors=True)
                if process.returncode:
                    raise RuntimeError('FujiMod SD boot v2 automatic-start construction failed; see '+str(build_log))
        if installable:
            build_progress.phase("Packaging firmware update DAT")
            update=[sys.executable,'-m','tools.firmware_update','--firmware',target,
                    '--mods',str(mods_output),'--output',str(output/update_file(target))]
            process=build_process.run(update,cwd=ROOT,env=identity,stdout=log,stderr=subprocess.STDOUT)
            if process.returncode:raise RuntimeError('FujiMod DAT construction failed; see '+str(build_log))
    # The SD boot v2 package reads the settings the image recorded; the bundle
    # itself ships without that receipt.
    (mods_output/'source-inputs.json').unlink(missing_ok=True)
    bundle_mods=output/'mods'
    if bundle_mods.exists():raise RuntimeError('FujiMod bundle already contains mods/')
    mods_output.rename(bundle_mods)
    manifest=json.loads((output/'mods/manifest.json').read_text())
    guide = owner_guide(selection,mode,image_mode,manifest['availability'],installable)
    if stock is not None:
        guide += f'\nX-E3 SD startup variant {selector}. Use this bundle with the matching stock startup variant.\n'
    (output/'README.md').write_text(guide)
    artifact_paths=[output/'sources.json',output/'README.md',output/'build.log',
                    *sorted((output/'mods').rglob('*')),*sorted((output/'loader').rglob('*')),
                    *sorted((output/'sd-card').rglob('*')),
                    *sorted((output/'rescue-sd-card').rglob('*')),
                    *([output/'sd-card.json'] if image_mode=='sd-boot-v2' else [])]
    if image_mode==XPP_V2:
        artifact_paths += sorted((output/'release').rglob('*'))
    artifacts={str(p.relative_to(output)):dict(bytes=p.stat().st_size,sha256=digest(p.read_bytes()))
               for p in artifact_paths if p.is_file()}
    from decomp.tools import mod
    record=dict(schema=1,product='FujiMod',selection=selection,build_mode=mode,image_mode=image_mode,
                built_utc=mod.build_timestamp(),source_fingerprint=source['fingerprint'],installable=installable,
                availability=manifest['availability'],artifacts=artifacts,
                validation=dict(construction='verified',walkthroughs='not run',camera='not tested'))
    if stock is not None:
        record['xpp_stock'] = stock
    (output/'fujimod.json').write_text(json.dumps(record,indent=2)+'\n')
    build_progress.phase("Verifying bundle")
    verify(output)
    # XPP manifests include linked libraries in the availability table.
    availability=[row for row in record['availability'] if not row['name'].startswith('lib-')]
    print(f'Verified FujiMod bundle: {output} ({sum(m["available"] for m in availability)}/{len(availability)} mods available; walkthroughs not run)',flush=True)
    # A selection that leaves mods out links more than once; the last line is the bundle's image.
    for line in [line for line in build_log.read_text().splitlines() if mod_region_room.ROOM in line][-1:]:
        print('  '+line,flush=True)
    if leave_out:print('  left out on request: '+', '.join(selection['left_out']),flush=True)
    for row in missing:
        print('  unavailable '+row['name']+': '+'; '.join(r['message'] for r in row['reasons']),flush=True)
    return output


def main():
    parser=argparse.ArgumentParser(description=__doc__);commands=parser.add_subparsers(dest='command',required=True)
    b=commands.add_parser('build');b.add_argument('--target',required=True);b.add_argument('--out',type=Path)
    mode=b.add_mutually_exclusive_group();mode.add_argument('--debug',action='store_true');mode.add_argument('--release',dest='debug',action='store_false');b.set_defaults(debug=False)
    b.add_argument('--image-mode',choices=(*IMAGE_MODES,'latest'),default='sd-boot-v1-dual-boot',
                   help='latest: SD boot v2 where the body supports it, else the v1 dual boot')
    b.add_argument('--installable',action='store_true',help="Also build the body's update DAT for the stock updater")
    b.add_argument('--profile',type=Path,help='A personal profile (decomp/mods/profiles/): features hidden by default and options')
    b.add_argument('--camera-test',action='store_true',help="Add the selection's camera_test mods, for camera test bundles")
    b.add_argument('--device-selector',type=int,choices=tuple(xe3_startup.STARTUP_IMAGES),
                   help='X-E3 device variant for the verified stock startup files')
    b.add_argument('--stock-card',type=Path,help='Directory containing the selected X-E3 stock ffsys.bin and ffboot.bin, in place of files made from the update')
    b.add_argument('--subset',help="Build only one of the selection's named subsets (fujimod.json `subsets`)")
    b.add_argument('--leave-out',metavar='MOD',action='append',default=[],
                   help='Build without this selected mod, even a required one; repeat for more. fujimod.json records them as left_out')
    b.add_argument('--check-required',action='store_true',help="Refuse a release that builds a mod its firmware's required list leaves out")
    commands.add_parser('xe3-card',help='Build a shared X-E3 1.32 SD boot v2 ZIP for both selectors')
    v=commands.add_parser('verify');v.add_argument('bundle',type=Path)
    i=commands.add_parser('install');i.add_argument('bundle',type=Path);i.add_argument('volume',type=Path)
    args=parser.parse_args()
    try:
        from tools import mise_environment

        # Cargo and the compilers resolve through the checkout's mise toolchain.
        mise_environment.require()
        if args.command=='xe3-card':
            from tools.sd_boot import xe3_card
            from tools.workspace import preflight

            preflight.require([xe3_card.FIRMWARE])
            print('Verified X-E3 card ZIP:',xe3_card.build_card(build))
        elif args.command=='build':
            from tools.sd_boot.xpp_mods import check_stock_selection
            from tools.workspace import preflight

            check_stock_selection(args.target, args.device_selector, args.stock_card)
            preflight.require([args.target])
            image_mode=latest_image_mode(args.target,args.device_selector) if args.image_mode=='latest' else args.image_mode
            build(args.target,args.out,args.debug,image_mode=image_mode,installable=args.installable,
                  profile=args.profile,camera_test=args.camera_test,check_required=args.check_required,
                  device_selector=args.device_selector,stock_card=args.stock_card,subset=args.subset,leave_out=args.leave_out)
        else:
            verify(args.bundle)
            if args.command=='install':
                from tools.sd_boot.install import install
                install(args.bundle/'sd-card',args.volume)
            else:print('Verified FujiMod bundle:',args.bundle)
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError, mod_ninja.mod.ModError) as error:
        parser.exit(1, str(error)+'\n')


if __name__=='__main__':main()
