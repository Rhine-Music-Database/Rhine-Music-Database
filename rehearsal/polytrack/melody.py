"""Route the melody across register changes before making both masks and MIDI."""


def _intervals(voices, primary):
    """Sweep actual note edges, keeping distinct attacks even at the same pitch."""
    changes = {}
    for i, row in enumerate([*voices, primary]):
        for note in row:
            changes.setdefault(note[1], []).append((i, note))
            changes.setdefault(note[2], []).append((i, None))
    edges = sorted(changes)
    active = [None] * (len(voices) + 1)
    for a, b in zip(edges, edges[1:]):
        for i, note in changes[a]:
            active[i] = note
        yield a, b, active[:-1], active[-1]


def _transition(prev, current, before, after, lead):
    old, new = before[prev], after[current]
    if prev == current:
        return 0.0
    # A held backing note must not become the guide just because the singer
    # takes a breath. Only start a new excursion at an actual attack.
    if current != lead and new is before[current]:
        return float("inf")
    cost = 0.10
    if old and new:
        cost += 0.009 * min(12, abs(old[0] - new[0]))
    # Prefer handing off between notes to cutting a sustained vowel.
    if old and old is after[prev]:
        cost += 0.32
    if new and new is before[current]:
        cost += 0.32
    return cost


def _path(spans, lead):
    """Maximize supported singing time, charging a fixed cost per handoff."""
    scores = {lead: 0.0}
    previous = [None] * len(spans[0][2])
    history = []
    for a, b, active, primary in spans:
        links = {}
        updated = {}
        for i, note in enumerate(active):
            if note is None and i != lead:
                continue
            candidates = {
                j: value - _transition(j, i, previous, active, lead) for j, value in scores.items()
            }
            best = max(candidates, key=candidates.get)
            strength = 0.0
            if note:
                pitch, start, end, velocity = note
                # Velocity encodes the decoder's spectral and pitch confidence.
                strength = 0.35 + 0.65 * min(1.0, max(0.0, (velocity - 50) / 35))
                if i == lead:
                    strength += 0.18
                if primary and primary[0] == pitch:
                    strength += 0.35
                if end - start < 0.10 and i != lead:
                    strength *= 0.4
            updated[i] = candidates[best] + (b - a) * strength
            links[i] = best
        scores = updated
        previous = active
        history.append(links)
    # Charge both edges even for a stray detection at the start or end.
    index = max(scores, key=lambda i: scores[i] - (0.10 if i != lead else 0.0))
    path = []
    for links in reversed(history):
        path.append(index)
        index = links[index]
    return reversed(path)


def _distribute(active, previous, chosen, lead):
    """Keep sustained backing notes in their slots across melody handoffs."""
    pending = {i: note for i, note in enumerate(active) if note and i != chosen}
    routed = [None] * len(active)
    routed[lead] = active[chosen]
    for slot, note in enumerate(previous):
        if slot == lead or not note:
            continue
        source = next((i for i in pending if pending[i] is note), None)
        if source is not None:
            routed[slot] = pending.pop(source)
    # Prefer the original register when that slot is free.
    free = [i for i in range(len(active)) if i != lead and not routed[i]]
    for slot in free:
        routed[slot] = pending.pop(slot, None)
    for slot in free:
        if pending and not routed[slot]:
            routed[slot] = pending.popitem()[1]
    return routed


def arrange_lead(voices, lead_index=None, *, primary=()):
    """Return monophonic lines with a continuous guide at the zero-based lead slot.

    The first decoder pass, if supplied, votes for likely melody pitches but
    never adds notes. Each sounding source has exactly one destination.
    """
    if not voices:
        return [], None
    if lead_index is None:
        lead_index = max(
            range(len(voices)),
            key=lambda i: sum((b - a) * v for _, a, b, v in voices[i]),
        )
    if not 0 <= lead_index < len(voices):
        raise ValueError("lead_index outside voice list")
    if len(voices) == 1:
        return [list(voices[0])], lead_index

    spans = list(_intervals(voices, primary))
    output = [[] for _ in voices]
    if not spans:
        return output, lead_index
    last = [None] * len(voices)
    for (a, b, active, _), chosen in zip(spans, _path(spans, lead_index)):
        routed = _distribute(active, last, chosen, lead_index)
        for row, note, old in zip(output, routed, last):
            if note:
                start = row.pop()[1] if old is note else a
                row.append((note[0], start, b, note[3]))
        last = routed
    return output, lead_index
