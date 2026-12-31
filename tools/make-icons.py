#!/usr/bin/env python3
"""Draws the app's icon (assets/*.png) and the two stars of the favourites (qml/icons). Needs PySide6. An icon takes up 68 % of its canvas, as with every other app."""
import math
import os
from PySide6.QtCore import QPointF, QRectF, Qt
from PySide6.QtGui import QColor, QImage, QLinearGradient, QPainter, QPainterPath, QPen, QPolygonF
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def canvas(n):
    im = QImage(n, n, QImage.Format.Format_ARGB32)
    im.fill(0)
    p = QPainter(im)
    p.setRenderHint(QPainter.RenderHint.Antialiasing)
    return im, p


for name, (n, size) in {"app_pane": (84, 56), "icon": (84, 56), "mini": (80, 54), "tile_icon": (176, 120)}.items():
    im, p = canvas(n)
    p.translate((n - size) / 2, (n - size) / 2)
    p.scale(size / 100, size / 100)
    g = QLinearGradient(0, 0, 100, 100)
    g.setColorAt(0, QColor("#5cc8ff"))
    g.setColorAt(1, QColor("#1565a8"))
    p.setBrush(g)
    p.setPen(Qt.PenStyle.NoPen)
    p.drawRoundedRect(QRectF(0, 0, 100, 100), 18, 18)
    p.setPen(QPen(QColor("white"), 6, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
    p.setBrush(Qt.BrushStyle.NoBrush)
    p.drawRoundedRect(QRectF(17, 34, 66, 44), 7, 7)
    p.drawLine(QPointF(50, 34), QPointF(35, 18))
    p.drawLine(QPointF(50, 34), QPointF(65, 18))
    p.setPen(Qt.PenStyle.NoPen)
    p.setBrush(QColor("white"))
    p.drawPolygon(QPolygonF([QPointF(43, 45), QPointF(43, 67), QPointF(62, 56)]))
    p.end()
    im.save(os.path.join(HERE, "assets", name + ".png"))

for name, full in (("star", True), ("star_border", False)):
    im, p = canvas(64)
    path = QPainterPath()
    for i in range(10):
        r, a = (26 if i % 2 == 0 else 11), math.pi * i / 5 - math.pi / 2
        q = QPointF(32 + r * math.cos(a), 33 + r * math.sin(a))
        path.lineTo(q) if i else path.moveTo(q)
    path.closeSubpath()
    p.setPen(QPen(QColor("white"), 4, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin))
    p.setBrush(QColor("white") if full else Qt.BrushStyle.NoBrush)
    p.drawPath(path)
    p.end()
    im.save(os.path.join(HERE, "qml", "icons", name + ".png"))
