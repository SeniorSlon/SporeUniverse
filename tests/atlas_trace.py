"""Read complete Atlas events written after a player action starts."""


class AtlasTrace:
    def __init__(self, path):
        self.path = path
        self.offset = path.stat().st_size if path.exists() else 0

    def events(self):
        if not self.path.exists():
            return []
        with self.path.open("rb") as stream:
            if self.offset:
                # If the action interrupted a write, discard that pre-existing record.
                stream.seek(self.offset - 1)
                if stream.read(1) != b"\n":
                    stream.readline()
            records = stream.read().split(b"\n")[:-1]
        return [row.rstrip(b"\r").partition(b"\t")[2].decode("utf8") for row in records]
