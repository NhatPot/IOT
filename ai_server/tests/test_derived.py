from ai_server.app.derived import drying_class, estimate_minutes, need_after


def test_need_after():
    assert need_after(59.5, 59.6) is True
    assert need_after(60.0, 59.6) is False
    assert need_after(None, 59.6) is None


def test_estimate_minutes_crossings():
    assert estimate_minutes(50, 50, 50, 59.6) == 0
    assert estimate_minutes(70, 55, 50, 59.6) == 21
    assert estimate_minutes(70, 65, 55, 59.6) == 46
    assert estimate_minutes(70, 65, 65, 59.6) == "> 60 phút"


def test_drying_class():
    assert drying_class(9, 10, -0.6, 0.1) == ("SLOW", -1.0)
    assert drying_class(10, 10, -0.6, 0.1) == ("NORMAL", 0.0)
    assert drying_class(11, 10, -0.6, 0.1) == ("FAST", 1.0)

