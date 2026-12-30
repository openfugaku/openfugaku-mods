"""Find C function definitions quickly and without catastrophic backtracking.

A definition is a line that starts like a declaration (type words, then a
name and an opening parenthesis, with no `;`, `=`, `{` or `}` before it),
whose balanced declarator is followed by `{`. Function-pointer returns
are included. Used by context.py and draft.py.
"""
import re
import hashlib
from functools import lru_cache

_MAX_HEAD = 4000
_HEAD = re.compile(rf"^[A-Za-z_](?:[^\n;{{}}()=]*?|[^;{{}}()=]{{0,{_MAX_HEAD}}}?)(?:\(\s*\*+\s*)*\b([A-Za-z_]\w*)\s*\((?!\s*\*)", re.M)
_NOT_NAMES = {"if", "while", "for", "switch", "return", "sizeof", "else", "do", "__attribute__"}
_MAX_PARAMS = 4000  # characters; longer "parameter lists" are not definitions
_LITERAL_START = re.compile(r"[/\"']")


def source_digest(text):
    """Full translation-unit identity, ignoring only tool-owned markers.

    Keep string literals and other comments verbatim; preserve line counts so
    marker updates cannot conceal a changed __LINE__ expansion.
    """
    parts, i = [], 0
    while i < len(text):
        end = _skip_literal(text, i)
        if end > i:
            token = text[i:end]
            if token.startswith("/*") and token[2:].lstrip().startswith("NONMATCHING:"):
                parts.append(" " + "\n" * token.count("\n"))
            else:
                parts.append(token)
            i = end
        else:
            parts.append(text[i])
            i += 1
    return hashlib.sha256("".join(parts).encode()).hexdigest()


def definitions(text):
    """Yield (name, line number, first line) for each function definition."""
    for m, _ in definition_heads(text):
        end = text.find("\n", m.start())
        yield m.group(1), text.count("\n", 0, m.start()) + 1, text[m.start():len(text) if end < 0 else end].strip()


def defined_names(text):
    return {name for name, _, _ in definitions(text)}


def _skip_literal(text, i):
    """Index past a string/char literal or comment starting at i, else i."""
    if text.startswith("/*", i):
        close = text.find("*/", i + 2)
        return len(text) if close < 0 else close + 2
    if text.startswith("//", i):
        close = text.find("\n", i)
        return len(text) if close < 0 else close + 1
    if text[i] in "\"'":
        quote, j = text[i], i + 1
        while j < len(text) and text[j] != quote:
            j += 2 if text[j] == "\\" else 1
        return j + 1
    return i


def _skip_gap(text, i):
    while i < len(text):
        end = _skip_literal(text, i) if text[i] == "/" else i
        if end > i:
            i = end
        elif text[i].isspace():
            i += 1
        else:
            break
    return i


def _parameter_end(text, start, limit):
    depth, i = 1, start + 1
    while i < limit and depth:
        end = _skip_literal(text, i)
        if end > i:
            i = end
            continue
        if text[i] == "(":
            depth += 1
        elif text[i] == ")":
            depth -= 1
        elif text[i] in ";{}":
            return None
        i += 1
    return i if not depth else None


def _definition_brace(text, match):
    prefix = text[match.start():match.start(1)]
    if match.group(1) in _NOT_NAMES or re.search(r"\b(return|else|case)\b", prefix):
        return None
    limit = min(len(text), match.end() + _MAX_PARAMS)
    i = _parameter_end(text, match.end() - 1, limit)
    if i is None:
        return None
    for _ in range(prefix.count("(")):
        i = _skip_gap(text, i)
        if i >= limit or text[i] != ")":
            return None
        i = _skip_gap(text, i + 1)
        if i >= limit or text[i] != "(":
            return None
        i = _parameter_end(text, i, limit)
        if i is None:
            return None
    i = _skip_gap(text, i)
    return i if i < len(text) and text[i] == "{" else None


def definition_heads(text):
    parts, i, last = [], 0, 0
    while (candidate := _LITERAL_START.search(text, i)) is not None:
        i = candidate.start()
        end = _skip_literal(text, i)
        if end > i:
            parts.append(text[last:i])
            parts.append(re.sub(r"[^\n]", " ", text[i:end]))
            i = last = end
        else:
            i += 1
    parts.append(text[last:])
    clean = "".join(parts)
    for match in _HEAD.finditer(clean):
        brace = _definition_brace(clean, match)
        if brace is not None:
            yield match, brace


def spans(text):
    """Yield (name, head start, "{" index, index after the matching "}")
    for each function definition."""
    for m, i in definition_heads(text):
        name = m.group(1)
        open_brace, depth, k = i, 0, i
        while k < len(text):
            j = _skip_literal(text, k)
            if j != k:
                k = j
                continue
            if text[k] == "{":
                depth += 1
            elif text[k] == "}":
                depth -= 1
                if depth == 0:
                    break
            k += 1
        yield name, m.start(), open_brace, k + 1


@lru_cache(maxsize=16)
def _reduction_spans(text):
    return tuple(spans(text))


def reduce_to(text, keep, *, definition_spans=None):
    """TEXT with every function body except KEEP's replaced by ";" (the
    definition becomes a prototype). Static functions that a kept body
    names are kept too, transitively, so GCC can still inline them. Data,
    types, includes and file-level comments stay as they are."""
    found = _reduction_spans(text) if definition_spans is None else tuple(definition_spans)
    by_name = {}
    for item in found:
        by_name.setdefault(item[0], []).append(item)
    keep = set(keep)
    pending = list(keep)
    while pending:
        for name, start, open_brace, end in by_name.get(pending.pop(), []):
            for word in set(re.findall(r"[A-Za-z_]\w*", text[open_brace:end])):
                if word in by_name and word not in keep and any(
                        re.search(r"\bstatic\b", text[s:b]) for _, s, b, _ in by_name[word]):
                    keep.add(word)
                    pending.append(word)
    out, last = [], 0
    for name, start, open_brace, end in sorted(found, key=lambda f: f[1]):
        if name in keep or start < last:
            continue
        out.append(text[last:open_brace].rstrip())
        out.append(";")
        last = end
    out.append(text[last:])
    return "".join(out)
