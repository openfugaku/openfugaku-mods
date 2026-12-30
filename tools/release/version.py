"""Date-based Fujimod release versions."""

from __future__ import annotations

import datetime
import os
import re
from zoneinfo import ZoneInfo

PATTERN = re.compile(r'^(\d{4})\.(\d{2})\.(\d{2})(?:\.([2-9]|[1-9]\d+))?$')
EASTERN = ZoneInfo("America/New_York")


def for_date(date: datetime.date, counter: int = 1) -> str:
    value = f"{date.year:04d}.{date.month:02d}.{date.day:02d}"
    return value if counter == 1 else f"{value}.{counter}"


def validate(version) -> None:
    if not isinstance(version, str):
        raise ValueError(f"Release version must be a date version: {version!r}")
    match = PATTERN.fullmatch(version)
    if match is None:
        raise ValueError(f"Release version must be YYYY.MM.DD or YYYY.MM.DD.N: {version!r}")
    try:
        datetime.date(int(match.group(1)), int(match.group(2)), int(match.group(3)))
    except ValueError as error:
        raise ValueError(f"Release version has an invalid date: {version!r}") from error


def from_build_date(build_date: str) -> str:
    if not isinstance(build_date, str):
        raise ValueError(f"Build date must be YYYY-MM-DD: {build_date!r}")
    try:
        parsed = datetime.date.fromisoformat(build_date)
    except ValueError as error:
        raise ValueError(f"Build date must be YYYY-MM-DD: {build_date!r}") from error
    if parsed.isoformat() != build_date:
        raise ValueError(f"Build date must be YYYY-MM-DD: {build_date!r}")
    return for_date(parsed)


def _today() -> datetime.date:
    return datetime.datetime.now(EASTERN).date()


def current(environ=os.environ) -> str:
    if "FUJIMOD_VERSION" in environ:
        version = environ["FUJIMOD_VERSION"]
        validate(version)
        return version
    if "FUJIMOD_DATE" in environ:
        return from_build_date(environ["FUJIMOD_DATE"])
    return for_date(_today())


def next_release(version) -> str:
    validate(version)
    match = PATTERN.fullmatch(version)
    date = datetime.date(int(match.group(1)), int(match.group(2)), int(match.group(3)))
    return for_date(date + datetime.timedelta(days=1))
