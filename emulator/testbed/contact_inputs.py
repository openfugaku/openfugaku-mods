"""Synchronous host input transport over configured native contacts.

The caller supplies the checked contact-driver specification that it used to
configure the native board. Runtime input IDs, poses and queued acknowledgments
are checked against the board's public control-state API. Rotary drivers declare
signed edges_per_step (nonzero, magnitude at most 64). Each turn continues from
the fingerprint's current Gray phase and reports signed_edges.
This module contains no firmware-specific locations or UI policy.
"""

from collections.abc import Mapping
import json


def _plain(value):
    if isinstance(value, Mapping):
        return {key: _plain(item) for key, item in value.items()}
    if isinstance(value, (list, tuple)):
        return [_plain(item) for item in value]
    return value


def _json_object(value, description):
    if isinstance(value, str):
        try:
            value = json.loads(value)
        except (TypeError, ValueError) as error:
            raise ValueError(description + " is not valid JSON") from error
    if not isinstance(value, Mapping):
        raise ValueError(description + " must be an object")
    return dict(value)


def _integer(value, description, *, minimum=0):
    if type(value) is not int or value < minimum:
        raise ValueError(description + " must be an integer >= " + str(minimum))
    return value


class ContactInputs:
    """Drive checked contacts and wait for native queue or pose acknowledgment.

    ``driver`` is the exact specification installed by the native board, as
    ``connect_controls`` reads it back. Its control catalog must equal the
    runtime board catalog; a caller may omit it only for operations that need
    no poses or interfaces.

    ``ready(control_id, deadline)`` returns only after the caller's passive
    readiness condition holds. ``advance(delta_ticks)`` advances the board
    through the caller's ordinary execution path so installed instruction
    observers remain active. ``until(predicate, deadline)``, when supplied,
    runs that path until ``predicate`` holds: the predicate reads the native
    contact queue, so the caller's watched wait wakes at the queue's changes
    instead of every poll interval. Deadlines are absolute guest ticks.
    """

    def __init__(self, board, *, ready, advance, until=None, driver=None):
        if not callable(ready) or not callable(advance) or until is not None and not callable(until):
            raise TypeError("Contact inputs require readiness and guest-time callbacks")
        native = getattr(board, "native", None)
        if native is None:
            raise ValueError("Contact inputs require a native board")
        if not callable(getattr(native, "controls_connected", None)) or not native.controls_connected():
            raise ValueError("Native physical contacts are not configured")
        self.board = board
        self.native = native
        self._ready = ready
        self._advance = advance
        self._until = until
        self._explicit_driver = driver is not None
        self.spec = _plain(driver) if driver is not None else None

        state = self._control_state()
        queue = state.get("inputQueue")
        if not isinstance(queue, Mapping):
            raise ValueError("Native contact queue is not configured")
        catalog = state.get("inputs")
        if not isinstance(catalog, list):
            raise ValueError("Native control catalog is unavailable")
        self.catalog = _plain(catalog)
        self._validate_catalog(self.catalog)
        if self.spec is not None:
            self._validate_spec(self.spec)
            # The installed driver reports the catalog control_state reports, the modeled
            # supply's power-on position included.
            if self.spec["catalog"] != self.catalog:
                raise ValueError("Supplied contact driver catalog differs from the native control catalog")
        self.poll_ticks = (self.spec["poll_ticks"] if self.spec is not None
                           else 1_000)
        self.events = []
        self.diagnostics = {"last_interrupted_transition": None}

    def press(self, control_id, *, deadline, wait_ready=True):
        """Close a momentary contact. ``wait_ready=False`` closes it now, as a
        finger does: it does not wait for the caller's readiness condition,
        which holds a press back while stock switches displays (an X-E2S
        lost MENU and Q pressed 100-300 ms after the
        switch to the viewfinder; waiting for readiness pressed them 400 ms
        late, after the switch, where they opened)."""
        catalog = self._contact_catalog(control_id)
        if catalog.get("positions") is not None:
            raise ValueError("Persistent controls require position()")
        return self._contact_transition(control_id, None, deadline=deadline, release=False,
                                        wait_ready=wait_ready)

    def pulse(self, control_id):
        """Close and open a momentary contact now, as two queued transitions, without
        waiting for readiness or for stock to read either edge: a finger's tap that
        lands while stock is still opening a screen."""
        if self._contact_catalog(control_id).get("positions") is not None:
            raise ValueError("Persistent controls cannot pulse")
        actuator = self._actuator(control_id)["id"]
        self.native.contact_input(actuator, None, False)
        self.native.contact_input(actuator, None, True)

    def release(self, control_id, *, deadline):
        catalog = self._contact_catalog(control_id)
        if catalog.get("positions") is not None:
            raise ValueError("Persistent controls cannot be released")
        # A release is admitted immediately, including while prior transitions
        # are active. Native queue ordering keeps its acknowledgment intact.
        return self._contact_transition(control_id, None, deadline=deadline, release=True)

    def stage(self, control_id, stage_id, *, deadline):
        catalog = self._contact_catalog(control_id)
        stages = catalog.get("stages")
        stage_id = self._stage_id(stages, stage_id)
        if stage_id is None:
            raise ValueError("Contact stage is absent from the supported control catalog")
        return self._contact_transition(control_id, stage_id, deadline=deadline, release=False)

    def position(self, control_id, position_id, *, deadline):
        if not self._explicit_driver:
            raise ValueError("Persistent positions require an explicit checked contact driver")
        catalog = self._contact_catalog(control_id)
        choices = catalog.get("positions")
        if (not isinstance(position_id, str) or not isinstance(choices, list)
                or not any(isinstance(row, Mapping) and row.get("id") == position_id for row in choices)):
            raise ValueError("Position is absent from the supported control catalog")
        actuator = self._actuator(control_id)
        if actuator["momentary"]:
            raise ValueError("Momentary controls require press(), stage(), or release()")
        poses = [pose for pose in actuator["states"] if pose["position"] == position_id]
        if len(poses) != 1:
            raise ValueError("Position does not resolve to one configured actuator pose")
        pose = poses[0]
        # The native driver completes an unchecked persistent pose when the
        # contact queue applies it. A lens aperture ring changes the mounted
        # lens's own state and has no firmware scanner record to observe.

        self._wait_queue_idle(deadline)
        self._wait_ready(control_id, deadline)
        self.native.set_position(control_id, position_id)

        def accepted():
            state = self._control_state()
            return (state.get("positions", {}).get(control_id) == position_id
                    and self._matches(pose["ready"])
                    and self._matches(pose["expected"]))

        self._wait(accepted, deadline, "Persistent input acknowledgment timed out")
        result = self._ack(control_id, position_id, "position")
        result["checks"] = len(pose["ready"]) + len(pose["expected"])
        self.events.append(result)
        return result

    def turn(self, control_id, signed_steps, *, deadline):
        catalog = self._catalog_control(control_id)
        if catalog.get("supported") is not True or catalog.get("relative") is not True:
            raise ValueError("Control is not a supported relative rotary input")
        if (type(signed_steps) is not int or signed_steps == 0
                or not -(1 << 31) <= signed_steps < (1 << 31)):
            raise ValueError("Rotary steps must be a nonzero signed 32-bit integer")

        edges_per_step = None
        if self.spec is not None:
            interfaces = [row for row in self.spec["interfaces"]
                          if isinstance(row, Mapping) and row.get("kind") == "rotary"
                          and row.get("id") == control_id]
            if len(interfaces) != 1 or type(interfaces[0].get("edges_per_step")) is not int:
                raise ValueError("Rotary control does not resolve to one checked native interface")
            edges_per_step = interfaces[0]["edges_per_step"]
            if edges_per_step == 0 or abs(edges_per_step) > 64:
                raise ValueError("Rotary interface requires a nonzero native edge count with magnitude <= 64")
        # Without a checked driver, only legacy full-cycle inference is available.
        edge_choices = ((signed_steps * 4, -signed_steps * 4) if edges_per_step is None
                        else (signed_steps * edges_per_step,))

        self._wait_queue_idle(deadline)
        self._wait_ready(control_id, deadline)
        before = self._encoder_fingerprints()
        if not before:
            raise ValueError("No native encoder fingerprints are available")
        for state in before:
            self._validate_encoder_state(state)
            if state["events"]:
                raise ValueError("Native encoder inputs must begin with empty queues")
        now = self._now()
        edge_count = abs(edge_choices[0])
        duration = edge_count * max(state["phase_ticks"] for state in before)
        if now + duration >= 1 << 64 or now + duration > self._deadline(deadline):
            raise TimeoutError("Rotary phase schedule exceeds the guest-tick deadline")

        self.native.rotate_control(control_id, signed_steps)
        after = self._encoder_fingerprints()
        if len(after) != len(before):
            raise ValueError("Native encoder inventory changed during rotation")
        changed = [index for index, (old, new) in enumerate(zip(before, after)) if old != new]
        if len(changed) != 1:
            raise ValueError("Rotary input did not change exactly one native encoder")
        index = changed[0]
        old, queued = before[index], after[index]
        self._validate_encoder_state(queued)
        if (queued["phase"] != old["phase"] or queued["rest_phase"] != old["rest_phase"]
                or queued["phase_ticks"] != old["phase_ticks"]):
            raise ValueError("Native encoder phase identity changed while queuing rotation")

        schedules = [self._phase_schedule(now, edges, old["phase_ticks"], old["phase"])
                     for edges in edge_choices]
        matches = [(edges, schedule) for edges, schedule in zip(edge_choices, schedules)
                   if queued["events"] == schedule]
        if len(matches) != 1:
            raise ValueError("Native encoder queue differs from every checked signed edge schedule")
        signed_edges, expected_events = matches[0]
        if len(expected_events) != edge_count:
            raise ValueError("Native encoder queued an unexpected number of phase edges")

        for tick, _phase in expected_events:
            self._advance_to(tick, deadline)
            self._verify_encoder_progress(index, expected_events, deadline, before)
        self._verify_encoder_progress(index, expected_events, deadline, before)
        final = self._encoder_fingerprints()
        if (len(final) != len(before) or final[index]["events"]
                or final[index]["phase"] != expected_events[-1][1]):
            raise ValueError("Native encoder schedule did not drain to its scheduled final phase")
        result = self._ack(control_id, signed_steps, "turn")
        result.update(encoder_index=index, signed_edges=signed_edges, phase_ticks=old["phase_ticks"],
                      start_tick=now, end_tick=expected_events[-1][0], edges=len(expected_events),
                      final_phase=final[index]["phase"])
        self.events.append(result)
        return result

    def _contact_transition(self, control_id, stage, *, deadline, release, wait_ready=True):
        deadline = self._deadline(deadline)
        self._contact_catalog(control_id)
        actuator = self._actuator(control_id) if self.spec is not None else None
        if release and actuator is None:
            raise ValueError("Release requires an explicit checked contact driver")
        actuator_id = actuator["id"] if actuator is not None else control_id
        if actuator is not None:
            pose = self._momentary_pose(actuator, stage=stage, release=release)
            target = pose["position"]
            if not pose["ready"] or not pose["expected"]:
                raise ValueError("Contact pose has no checked scanner acknowledgment")
        elif stage is not None:
            target = stage
            pose = None
        else:
            target = None
            pose = None

        if not release:
            self._wait_queue_idle(deadline)
            if wait_ready:
                self._wait_ready(control_id, deadline)
        before_state = self._control_state()
        before_queue = self._queue(before_state)
        old_position = before_state.get("positions", {}).get(actuator_id)
        before_work = before_queue["completed"] + before_queue["pending"] + int(before_queue["active"] is not None)
        self.native.contact_input(actuator_id, stage, release)
        after_state = self._control_state()
        after_queue = self._queue(after_state)
        accepted_total = after_queue["completed"] + after_queue["pending"] + int(after_queue["active"] is not None)
        requested_target = after_queue["requested"].get(actuator_id)
        if target is None:
            target = requested_target or after_state.get("positions", {}).get(actuator_id)
            if not isinstance(target, str):
                raise ValueError("Native contact queue did not expose its requested pose")
        if actuator is not None and target not in [state["position"] for state in actuator["states"]]:
            raise ValueError("Native contact target is absent from the configured actuator")
        if actuator is None and accepted_total == before_work:
            raise ValueError("Contact produced no queued acknowledgment and has no checked pose driver")

        def accepted():
            state = self._control_state()
            queue = self._queue(state)
            position = state.get("positions", {}).get(actuator_id)
            request_ok = actuator_id not in queue["requested"] if release else queue["requested"].get(actuator_id) in (None, target)
            position_ok = position == target
            scanner_ok = (pose is None or
                          (self._matches(pose["ready"]) and self._matches(pose["expected"])))
            return (queue["completed"] == accepted_total
                    and queue["pending"] == 0 and queue["active"] is None
                    and request_ok and position_ok and scanner_ok)

        try:
            self._wait(accepted, deadline, "Native contact acknowledgment timed out")
        except BaseException as error:
            try:
                diagnostic = self._transition_diagnostic(control_id, actuator_id, stage,
                    target, accepted_total, deadline, pose, release, error)
            except BaseException as diagnostic_error:
                try:
                    diagnostic = dict(control=control_id,
                        transition="release" if release else "contact",
                        diagnostic_error=type(diagnostic_error).__name__)
                    self.diagnostics["last_interrupted_transition"] = diagnostic
                except BaseException:
                    pass
            else:
                self.diagnostics["last_interrupted_transition"] = diagnostic
            raise
        final_position = self._control_state().get("positions", {}).get(actuator_id)
        result = self._ack(control_id, final_position,
                           "release" if release else "contact")
        result.update(completed=accepted_total,
                      queued_before=before_queue["pending"] + int(before_queue["active"] is not None),
                      position_changed=old_position != final_position)
        if pose is not None:
            result["checks"] = len(pose["ready"]) + len(pose["expected"])
        self.events.append(result)
        return result

    def _transition_diagnostic(self, control_id, actuator_id, stage, target,
                               accepted_total, deadline, pose, release, error):
        """Retain one bounded snapshot when an acknowledgment wait is interrupted."""
        record = dict(control=control_id, actuator=actuator_id,
            transition="release" if release else "contact", stage=stage,
            target=target, deadline_tick=deadline,
            error=dict(type=type(error).__name__, message=str(error)[:256]),
            expected=dict(queue=dict(completed=accepted_total, pending=0, active=None,
                actuator_request=(dict(absent=True) if release else
                                  dict(value_one_of=[None, target]))),
                position=target),
            actual=dict(queue=None, position=None), pose_checks=None)

        try:
            record["tick"] = self._now()
        except Exception as snapshot_error:
            record["tick_error"] = type(snapshot_error).__name__

        try:
            state = self._control_state()
            queue = self._queue(state)
            position = state.get("positions", {}).get(actuator_id)
            requests = queue["requested"]
            record["actual"].update(queue=dict(completed=queue["completed"],
                pending=queue["pending"], active=queue["active"],
                actuator_request_present=actuator_id in requests,
                actuator_request_value=requests.get(actuator_id)), position=position)
        except Exception as snapshot_error:
            record["actual"]["queue_error"] = dict(
                type=type(snapshot_error).__name__, message=str(snapshot_error)[:256])

        if pose is not None:
            record["pose_checks"] = self._pose_check_snapshot(pose)
        return record

    def _pose_check_snapshot(self, pose):
        """Capture at most 128 combined expected/actual pose bytes."""
        all_checks = [(name, check) for name in ("ready", "expected")
                      for check in pose[name]]
        checks = all_checks[:16]
        remaining = 128
        rows = {"ready": [], "expected": []}
        for index, (name, check) in enumerate(checks):
            expected = check["bytes"]
            remaining_checks = len(checks) - index
            capture_length = min(len(expected), remaining // (2 * remaining_checks))
            row = dict(address=check["address"], pointer=check.get("pointer"),
                expected_bytes=expected[:capture_length], actual_bytes=[],
                length=len(expected), captured_length=capture_length,
                truncated=capture_length < len(expected), matches=None)
            try:
                address = check["address"]
                pointer = check.get("pointer")
                if pointer is not None:
                    base = self.board.read_memory(pointer, 4)
                    if len(base) != 4:
                        raise ValueError("Pose check pointer did not return four bytes")
                    address += int.from_bytes(base, "little")
                row["resolved_address"] = address
                actual = self.board.read_memory(address, capture_length)
                row["actual_bytes"] = list(actual)
                if capture_length == len(expected):
                    row["matches"] = (len(actual) == len(expected)
                        and bytes(actual) == bytes(expected))
            except Exception as read_error:
                row["read_error"] = dict(type=type(read_error).__name__,
                    message=str(read_error)[:256])
            remaining -= len(row["expected_bytes"]) + len(row["actual_bytes"])
            rows[name].append(row)
        return dict(ready=rows["ready"], expected=rows["expected"],
            omitted_checks=max(0, len(all_checks) - len(checks)),
            byte_limit=128, byte_payload_bytes=128 - remaining)

    def _contact_catalog(self, control_id):
        row = self._catalog_control(control_id)
        if row.get("supported") is not True:
            raise ValueError("Control is unsupported: " + str(row.get("unavailable") or control_id))
        if row.get("positions") is not None:
            return row
        if row.get("relative") is True or row.get("kind") in ("rotary", "ring"):
            actuator = self._actuator(control_id)
            if not actuator["momentary"]:
                raise ValueError("Relative controls require a checked momentary press actuator")
        return row

    @staticmethod
    def _stage_id(stages, requested):
        if not isinstance(requested, str) or not isinstance(stages, list):
            return None
        ids = [row.get("id") for row in stages if isinstance(row, Mapping)]
        exact = [stage_id for stage_id in ids if stage_id == requested]
        if len(exact) == 1:
            return exact[0]
        if exact:
            return None
        if requested.endswith("_press"):
            normalized = requested.removesuffix("_press")
            matches = [stage_id for stage_id in ids if stage_id == normalized]
            if len(matches) == 1:
                return matches[0]
        return None

    @staticmethod
    def _momentary_pose(actuator, *, stage, release):
        if actuator["momentary"] is not True:
            raise ValueError("Persistent controls cannot use contact transitions")
        states = actuator["states"]
        if len(states) < 2:
            raise ValueError("Momentary actuator has no declared pressed pose")
        if release:
            return states[0]
        if stage is None:
            if len(states) != 2:
                raise ValueError("Control press does not resolve to one declared pose")
            return states[1]
        matches = [pose for pose in states[1:] if pose["position"] == stage]
        if len(matches) != 1:
            raise ValueError("Contact stage does not resolve to one configured actuator pose")
        return matches[0]

    def _catalog_control(self, control_id):
        if not isinstance(control_id, str) or not control_id:
            raise ValueError("Control ID must be a nonempty string")
        rows = [row for row in self.catalog
                if isinstance(row, Mapping) and row.get("id") == control_id]
        if len(rows) != 1:
            raise ValueError("Control ID does not resolve uniquely in the native catalog")
        return rows[0]

    def _actuator(self, control_id):
        if self.spec is None:
            raise ValueError("This operation requires the explicit checked contact driver")
        rows = [row for row in self.spec["actuators"]
                if isinstance(row, Mapping) and row.get("id") == control_id]
        if not rows:
            rows = [row for row in self.spec["actuators"]
                    if isinstance(row, Mapping) and row.get("id") == control_id + ".press"]
        if len(rows) != 1:
            raise ValueError("Control does not resolve to one configured actuator")
        actuator = rows[0]
        states = actuator.get("states")
        if type(actuator.get("momentary")) is not bool or not isinstance(states, list) or not states:
            raise ValueError("Configured contact actuator is malformed")
        for pose in states:
            if (not isinstance(pose, Mapping) or not isinstance(pose.get("position"), str)
                    or not isinstance(pose.get("ready"), list) or not isinstance(pose.get("expected"), list)):
                raise ValueError("Configured contact pose is malformed")
        catalog = self._catalog_control(control_id)
        if actuator["momentary"]:
            stages = catalog.get("stages")
            if stages is not None:
                stage_ids = [row.get("id") for row in stages if isinstance(row, Mapping)]
                if stage_ids != [pose["position"] for pose in states[1:]]:
                    raise ValueError("Configured contact stages differ from the native control catalog")
            elif len(states) != 2:
                raise ValueError("Unpublished contact stages cannot be selected safely")
        else:
            choices = catalog.get("positions")
            choice_ids = [row.get("id") for row in choices if isinstance(row, Mapping)] if isinstance(choices, list) else None
            # A positioned control may rest at any declared pose (the X30 EV dial rests at 0).
            if choice_ids != [pose["position"] for pose in states] or catalog.get("initial") not in choice_ids:
                raise ValueError("Configured actuator positions differ from the native control catalog")
        return actuator

    def _validate_spec(self, spec):
        if not isinstance(spec, Mapping):
            raise ValueError("Explicit contact driver must be an object")
        _integer(spec.get("poll_ticks"), "Contact poll interval", minimum=1)
        _integer(spec.get("max_phase_ticks"), "Contact acknowledgment limit", minimum=1)
        for key in ("catalog", "actuators", "interfaces"):
            if not isinstance(spec.get(key), list):
                raise ValueError("Explicit contact driver has no " + key)
        catalog_ids = [row.get("id") for row in spec["catalog"] if isinstance(row, Mapping)]
        if len(catalog_ids) != len(spec["catalog"]) or len(catalog_ids) != len(set(catalog_ids)):
            raise ValueError("Explicit contact driver catalog IDs are ambiguous")
        actuator_ids = [row.get("id") for row in spec["actuators"] if isinstance(row, Mapping)]
        if len(actuator_ids) != len(spec["actuators"]) or len(actuator_ids) != len(set(actuator_ids)):
            raise ValueError("Explicit contact driver actuator IDs are ambiguous")

    @staticmethod
    def _validate_catalog(catalog):
        if any(not isinstance(row, Mapping) or not isinstance(row.get("id"), str)
               or not row.get("id") or type(row.get("supported")) is not bool
               for row in catalog):
            raise ValueError("Native control catalog is malformed")
        ids = [row["id"] for row in catalog]
        if len(ids) != len(set(ids)):
            raise ValueError("Native control catalog IDs are ambiguous")

    def _control_state(self):
        return _json_object(self.native.control_state(), "Native control state")

    @staticmethod
    def _queue(state):
        queue = state.get("inputQueue")
        if not isinstance(queue, Mapping):
            raise ValueError("Native contact queue is unavailable")
        pending = _integer(queue.get("pending"), "Native pending contact count")
        completed = _integer(queue.get("completed"), "Native completed contact count")
        active = queue.get("active")
        if active is not None and not isinstance(active, Mapping):
            raise ValueError("Native active contact state is malformed")
        requested = queue.get("requested")
        if not isinstance(requested, Mapping):
            raise ValueError("Native requested contact map is malformed")
        return dict(pending=pending, active=active, completed=completed, requested=dict(requested))

    def _wait_queue_idle(self, deadline):
        self._wait(lambda: (lambda queue: queue["pending"] == 0 and queue["active"] is None)(
            self._queue(self._control_state())), deadline, "Native contact queue did not become idle")

    def _wait_ready(self, control_id, deadline):
        self._deadline(deadline)
        if self._ready(control_id, deadline) is False:
            raise TimeoutError("Input readiness was not reached before the guest-tick deadline")
        if self._now() > deadline:
            raise TimeoutError("Input readiness exceeded the guest-tick deadline")

    def _wait(self, predicate, deadline, message):
        deadline = self._deadline(deadline)
        if self._until is not None:
            start = self._now()
            if predicate():
                return
            try:
                self._until(predicate, deadline)
            except TimeoutError as error:
                raise TimeoutError(message) from error
            # Acknowledgments are observed at poll intervals from the wait's
            # start, as the polling loop below does. Stock reads the key event
            # after the scanner state matches; finishing the interval keeps the
            # guest time it has to consume the input before the host looks.
            boundary = start - (start - self._now()) // self.poll_ticks * self.poll_ticks
            if boundary > self._now():
                self._advance_to(min(boundary, deadline), deadline)
            return
        while True:
            if predicate():
                return
            now = self._now()
            if now >= deadline:
                raise TimeoutError(message)
            self._advance_once(min(self.poll_ticks, deadline - now), deadline)

    def _advance_to(self, target, deadline):
        deadline = self._deadline(deadline)
        if target > deadline:
            raise TimeoutError("Native input schedule exceeds the guest-tick deadline")
        while self._now() < target:
            self._advance_once(min(target - self._now(), deadline - self._now()), deadline)

    def _advance_once(self, ticks, deadline):
        if type(ticks) is not int or ticks <= 0:
            raise TimeoutError("Guest-time deadline was reached before input acknowledgment")
        before = self._now()
        self._advance(ticks)
        after = self._now()
        if after <= before:
            raise TimeoutError("Guest-time advance made no progress")
        if after > deadline:
            raise TimeoutError("Guest-time advance exceeded the input deadline")
        failure = getattr(self.board, "failure", None)
        if failure:
            raise RuntimeError("Native board failed while awaiting input: " + str(failure))

    def _deadline(self, deadline):
        deadline = _integer(deadline, "Guest-tick deadline")
        if deadline < self._now():
            raise TimeoutError("Guest-tick deadline has already passed")
        return deadline

    def _now(self):
        now_method = getattr(self.native, "now", None)
        now = now_method() if callable(now_method) else getattr(self.board, "virtual_ticks", None)
        return _integer(now, "Native guest clock")

    def _matches(self, checks):
        for check in checks:
            if not isinstance(check, Mapping):
                raise ValueError("Configured pose acknowledgment is malformed")
            address = _integer(check.get("address"), "Pose check address")
            expected = check.get("bytes")
            pointer = check.get("pointer")
            if (not isinstance(expected, list) or not expected
                    or any(type(byte) is not int or not 0 <= byte <= 255 for byte in expected)):
                raise ValueError("Configured pose acknowledgment bytes are malformed")
            if pointer is not None:
                pointer = _integer(pointer, "Pose check pointer")
                base = self.board.read_memory(pointer, 4)
                if len(base) != 4:
                    raise ValueError("Pose check pointer did not return four bytes")
                address += int.from_bytes(base, "little")
            try:
                actual = self.board.read_memory(address, len(expected))
            except Exception:
                if pointer is not None:
                    return False
                raise
            if bytes(actual) != bytes(expected):
                return False
        return True

    def _encoder_fingerprints(self):
        value = self.native.device_state_values("encoder")
        if isinstance(value, str):
            try:
                value = json.loads(value)
            except (TypeError, ValueError) as error:
                raise ValueError("Native encoder fingerprints are invalid JSON") from error
        if not isinstance(value, list):
            raise ValueError("Native encoder fingerprints are unavailable")
        return [_plain(row) for row in value]

    @staticmethod
    def _validate_encoder_state(state):
        if not isinstance(state, Mapping):
            raise ValueError("Native encoder fingerprint is malformed")
        phase = _integer(state.get("phase"), "Native encoder phase")
        rest = _integer(state.get("rest_phase"), "Native encoder rest phase")
        _integer(state.get("phase_ticks"), "Native encoder phase clock", minimum=1)
        if phase > 3 or rest > 3 or not isinstance(state.get("events"), list):
            raise ValueError("Native encoder fingerprint has an invalid phase schedule")

    def _verify_encoder_progress(self, index, expected, deadline, before):
        while True:
            now = self._now()
            states = self._encoder_fingerprints()
            if len(states) != len(before) or not 0 <= index < len(states):
                raise ValueError("Native encoder inventory changed during rotation")
            for state in states:
                self._validate_encoder_state(state)
            for other_index, (old, current) in enumerate(zip(before, states)):
                if other_index != index:
                    if current != old:
                        raise ValueError("Unrelated native encoder changed during rotation")
                elif ({key: value for key, value in current.items()
                       if key not in ("phase", "events")}
                      != {key: value for key, value in old.items()
                          if key not in ("phase", "events")}):
                    raise ValueError("Native encoder identity changed during rotation")
            consumed = sum(1 for tick, _phase in expected if tick <= now)
            state = states[index]
            expected_phase = before[index]["phase"] if consumed == 0 else expected[consumed - 1][1]
            if state["events"] != expected[consumed:] or state["phase"] != expected_phase:
                raise ValueError("Native encoder queue or phase did not follow its declared schedule")
            if consumed == len(expected):
                if state["events"] != [] or state["phase"] != expected[-1][1]:
                    raise ValueError("Native encoder schedule did not drain to its scheduled final phase")
                return
            next_tick = expected[consumed][0]
            if next_tick <= now:
                raise ValueError("Native encoder left a due edge in its queue")
            self._advance_to(next_tick, deadline)

    @staticmethod
    def _phase_schedule(now, signed_edges, phase_ticks, phase):
        order = (0, 1, 3, 2)
        start = order.index(phase)
        direction = 1 if signed_edges >= 0 else -1
        events = []
        tick = now
        for edge in range(1, abs(signed_edges) + 1):
            tick += phase_ticks
            events.append([tick, order[(start + direction * edge) % 4]])
        return events

    def _ack(self, control_id, value, kind):
        return dict(kind=kind, control=control_id, value=value,
                    tick=self._now(), instructions=getattr(self.board, "instructions", None))
