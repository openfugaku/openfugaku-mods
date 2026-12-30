"""Parse a target symbol map without selecting process-global build state."""
from pathlib import Path
import subprocess


def read(symbol_path, *, decomp_root, repository=None, head=None):
    """Return symbol addresses and unresolved duplicate-name diagnostics.

    ``symbol_path`` may be a file or a directory of symbol files. ``repository``
    and ``head`` are optional; when supplied, committed duplicate entries take
    precedence just as they do in the normal build symbol loader.
    """
    symbol_path, decomp_root = Path(symbol_path), Path(decomp_root)
    files = sorted(symbol_path.glob("*.txt")) if symbol_path.is_dir() else [symbol_path]
    entries = []
    for file in files:
        for line in file.read_text().splitlines():
            words = line.split("#", 1)[0].split()
            if words:
                entries.append((int(words[0], 16), words[1], file.name.startswith("00-"), file))
    deleted = {address for address, name, seed, _ in entries if name == "-" and not seed}
    entries = [entry for entry in entries
               if entry[1] != "-" and not (entry[2] and entry[0] in deleted)]
    named = {address for address, _, seed, _ in entries if not seed}
    active = [entry for entry in entries if not (entry[2] and entry[0] in named)]
    by_name = {}
    for entry in active:
        by_name.setdefault(entry[1], []).append(entry)

    conflicts = []
    symbols = {}
    committed = {}
    repo, selected_head = Path(repository) if repository is not None else None, head

    def was_committed(entry):
        nonlocal repo, selected_head
        address, name, _, file = entry
        if file not in committed:
            known = set()
            if repo is None:
                committed[file] = known
                return False
            if selected_head is None:
                selected_head = subprocess.check_output(
                    ["git", "-C", str(repo), "rev-parse", "HEAD"], text=True).strip()
            relative = "decomp/" + str(file.relative_to(decomp_root))
            result = subprocess.run(["git", "-C", str(repo), "show", f"{selected_head}:{relative}"],
                                    capture_output=True, text=True)
            if result.returncode == 0:
                for line in result.stdout.splitlines():
                    words = line.split("#", 1)[0].split()
                    if len(words) >= 2:
                        known.add((int(words[0], 16), words[1]))
            committed[file] = known
        return (address, name) in committed[file]

    for name, candidates in by_name.items():
        winner = candidates[0]
        if len({entry[0] for entry in candidates}) > 1:
            winner = next((entry for entry in candidates if not entry[2] and was_committed(entry)),
                          next((entry for entry in candidates if was_committed(entry)), winner))
            for loser in candidates:
                if loser[0] == winner[0]:
                    continue
                conflict = dict(name=name, kept=winner[0],
                                kept_file=str(winner[3].relative_to(decomp_root)),
                                ignored=loser[0],
                                ignored_file=str(loser[3].relative_to(decomp_root)))
                if conflict not in conflicts:
                    conflicts.append(conflict)
        symbols[name] = winner[0]
    for address, name, seed, _ in entries:
        if seed and address in named and name not in symbols:
            symbols[name] = address
    return symbols, conflicts
