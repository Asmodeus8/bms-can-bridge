import os
import socket
import sys

import pytest

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", "sim")))

CHANNEL = os.environ.get("CAN_CHANNEL", "vcan0")


def pytest_collection_modifyitems(config, items):
    try:
        s = socket.socket(socket.PF_CAN, socket.SOCK_RAW, socket.CAN_RAW)
        s.bind((CHANNEL,))
        s.close()
    except OSError as e:
        skip = pytest.mark.skip(reason=f"{CHANNEL} not available: {e}")
        for item in items:
            item.add_marker(skip)


@pytest.fixture
def rig_factory():
    from rig import Rig

    rigs = []

    def make(pack, **kw):
        r = Rig(pack, channel=CHANNEL, **kw)
        rigs.append(r)
        return r

    yield make
    for r in rigs:
        r.close()
