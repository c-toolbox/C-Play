# SPDX-License-Identifier: GPL-3.0-or-later

import pytest


@pytest.fixture
def anyio_backend():
    return "asyncio"
