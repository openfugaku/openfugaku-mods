"""Read the mod source dirty flag without materializing a full Git status."""
import subprocess


SOURCE_PATHS = (
    'decomp/mods', 'decomp/tools', 'decomp/include', 'decomp/app', 'firmware',
    'repos', 'fujimod', '.gitmodules',
)


def source_is_dirty(root):
    """Stop at the first change; preserve staged and untracked dirtiness."""
    for options in ((), ('--cached',)):
        result = subprocess.run(
            ['git', 'diff', '--quiet', '--no-ext-diff', *options, '--', *SOURCE_PATHS],
            cwd=root, capture_output=True, check=False)
        if result.returncode == 1:
            return True
        result.check_returncode()
    result = subprocess.run(
        ['git', 'ls-files', '--others', '--exclude-standard', '-z', '--', *SOURCE_PATHS],
        cwd=root, capture_output=True, check=True)
    return bool(result.stdout)
