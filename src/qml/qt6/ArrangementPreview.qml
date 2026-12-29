// SPDX-License-Identifier: GPL-3.0-or-later
pragma ComponentBehavior: Bound

import QtQuick

// Project the planned planes from the viewer's position. No render textures,
// show state or network sync are involved, even when a layer is hidden.
Canvas {
    id: preview
    required property var planes
    required property var options
    required property bool dome
    onPlanesChanged: requestPaint()
    onOptionsChanged: requestPaint()
    onDomeChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    onPaint: {
        const ctx = getContext("2d");
        ctx.fillStyle = "#131c29";
        ctx.fillRect(0, 0, width, height);
        if (!planes.length || width < 40 || height < 40)
            return;

        const rad = Math.PI / 180;
        const cx = width / 2, cy = height / 2;
        const centre = options.centre;
        const span = options.layout === 1 ? 360 : Math.min(360, Math.max(40, options.span * 1.12));
        const radius = Math.min(cx, cy) - 20;
        // Zenith at the centre, horizon inside the disk when layers extend below it.
        let high = -90, low = 90;
        for (const p of planes) {
            const halfHeight = Math.atan2(p.height / 2, options.distance) / rad;
            high = Math.max(high, p.elevation + halfHeight);
            low = Math.min(low, p.elevation - halfHeight);
        }
        const extent = Math.max(90, 90 - low);
        // Keep the angular scales equal for narrow arcs. Include the horizon
        // when there is room for it, and keep the poles inside the map.
        const scale = Math.min((width - 18) / span, (height - 16) / (high - low + 10));
        const vertical = Math.min(90, (height - 16) / (2 * scale));
        const aim = Math.max(vertical - 90, Math.min(90 - vertical, (high + low) / 2));
        function project(az, el) {
            if (preview.dome) {
                const r = (90 - el) * radius / extent;
                return [cx + r * Math.sin(az * rad), cy + r * Math.cos(az * rad)];
            }
            return [cx + (az - centre) * scale, cy - (el - aim) * scale];
        }
        ctx.lineWidth = 1;
        ctx.textAlign = "center";
        ctx.textBaseline = "middle";
        ctx.font = "11px sans-serif";
        ctx.fillStyle = "#9caec6";
        for (let el = -60; el <= 90; el += 30) {
            ctx.beginPath();
            ctx.strokeStyle = el === 0 ? "#748aa1" : "#304053";
            if (dome) {
                if (90 - el > extent)
                    continue;
                ctx.arc(cx, cy, (90 - el) * radius / extent, 0, 2 * Math.PI);
            } else {
                const y = project(centre, el)[1];
                ctx.moveTo(0, y);
                ctx.lineTo(width, y);
            }
            ctx.stroke();
        }
        for (let az = Math.ceil((centre - 180) / 30) * 30; az < centre + 180; az += 30) {
            ctx.beginPath();
            const top = project(az, 90), bottom = project(az, dome ? 90 - extent : -90);
            ctx.moveTo(top[0], top[1]);
            ctx.lineTo(bottom[0], bottom[1]);
            ctx.strokeStyle = "#304053";
            ctx.stroke();
            if (az % 90 === 0 || !dome && span < 160) {
                const label = project(az, dome ? 90 - extent - 10 * extent / radius : aim - vertical + 8 / scale);
                if (label[0] > 18 && label[0] < width - 18)
                    ctx.fillText(((az + 540) % 360 - 180) + "°", label[0], label[1]);
            }
        }

        // Local x/y on a tangent plane, pitched by elevation then turned by azimuth.
        // Sample each edge because straight 3D lines curve in both projections.
        ctx.font = "bold 13px sans-serif";
        function draw(p, index, az) {
            const tilt = p.elevation * rad;
            const sin = Math.sin(tilt), cos = Math.cos(tilt);
            const d = preview.options.distance;
            const focus = preview.options.layout === 3 && preview.options.focus === index;
            ctx.beginPath();
            for (let edge = 0; edge < 4; ++edge) {
                for (let k = 0; k <= 16; ++k) {
                    const t = k / 8 - 1;
                    const x = [t, 1, -t, -1][edge] * p.width / 2;
                    const y = [-1, t, 1, -t][edge] * p.height / 2;
                    const depth = d * cos - y * sin;
                    const point = project(az + Math.atan2(x, depth) / rad,
                        Math.atan2(d * sin + y * cos, Math.sqrt(depth * depth + x * x)) / rad);
                    if (edge === 0 && k === 0)
                        ctx.moveTo(point[0], point[1]);
                    else
                        ctx.lineTo(point[0], point[1]);
                }
            }
            ctx.closePath();
            ctx.fillStyle = focus ? "#985724" : index % 2 ? "#245678" : "#195e62";
            ctx.strokeStyle = focus ? "#ffc481" : "#86d9ec";
            ctx.fill();
            ctx.stroke();
            const label = project(az, p.elevation);
            ctx.fillStyle = "#ffffff";
            ctx.fillText(String(index + 1), label[0], label[1]);
        }
        planes.forEach((p, index) => {
            const az = centre + ((p.azimuth - centre + 540) % 360) - 180;
            draw(p, index, az);
            if (!preview.dome && Math.abs(az - centre) > 90 && span === 360)
                draw(p, index, az + (az < centre ? 360 : -360));
        });
    }
}
