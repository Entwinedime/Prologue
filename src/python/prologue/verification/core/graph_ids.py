"""Resolve graph declarations by their explicit wire identities."""


def id_index(rows, key="id"):
    index = {}
    for row in rows:
        identity = row[key]
        if type(identity) is not int or identity < 0 or identity in index:
            raise ValueError(f"invalid or duplicate graph {key}: {identity}")
        index[identity] = row
    return index


def by_id(rows, identity, key="id"):
    if 0 <= identity < len(rows) and rows[identity][key] == identity:
        return rows[identity]
    for row in rows:
        if row[key] == identity:
            return row
    raise ValueError(f"undefined graph {key}: {identity}")


def root_scope(graph):
    root, = (scope for scope in graph["scopes"] if scope["parent"] is None)
    return root


def trace_event_ids(record):
    return {event["id"]: live for event, live in zip(record["graph"]["events"], record["event_ids"], strict=True)}
