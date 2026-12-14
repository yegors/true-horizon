    // What the three world materials share: the sky's colour, the air between the eye and a far
    // thing, and the curve that takes the scene's light to the screen.

    vec3 toLinear(vec3 c) {
        return c * (c * (c * 0.305306011 + 0.682171111) + 0.012522878);
    }

    // The sky's colour (linear, before `tone`) looking along `d`, with the sun at `sun` (both unit,
    // y up). It is worked out as the air makes it, in one pass of the sun's light: how much of that
    // light reaches the air looked through, how the air turns it toward the eye (blue most of all,
    // and the haze mostly forward, round the sun), and how much air the line of sight crosses.
    // So the sky is deep overhead and pale at the horizon, a low sun turns the horizon gold on its
    // own side while the sky above stays blue, and after sunset the light sinks to a glow where the
    // sun went. `clear` is the clear air's depth straight up for red, green and blue; `haze` is the
    // dust's. The sky's light on itself, which one pass leaves out, is added as a plain blue.
    const vec3 clear = vec3(0.0487, 0.1134, 0.2780);
    const float haze = 0.010;
    vec3 sunThrough(float height) {
        return exp(-(clear + haze) / (max(height, 0.0) + 0.075));
    }
    vec3 skyColor(vec3 d, vec3 sun, float night) {
        float up = clamp(d.y, 0.0, 1.0);
        float c = dot(normalize(vec3(d.x, max(d.y, 0.0), d.z)), sun);
        float s = sun.y;
        // The light overhead came through thin high air; the light at the horizon through the thick of it.
        // And the gold of a low sun belongs to the sun's side of the sky: away from it the air that is
        // lit is the high air, which the light reached through less, so that side stays blue.
        float side = 0.5 + 0.5 * c;
        float ease = mix(0.45, mix(1.45, 1.0, clamp(s * 5.0, 0.0, 1.0)), side * side);
        vec3 reach = exp(-(clear + haze) * ease / (max(s, 0.0) + 0.8 * up + 0.075));
        float mie = 0.4524 / pow(1.5476 - 1.48 * min(c, 0.9995), 1.5);
        vec3 turned = clear * (0.75 * (1.0 + c * c)) + haze * 0.5 * mie;
        vec3 thick = 1.0 - exp(-(clear + haze) * (0.33 / (up + 0.038)));
        vec3 sky = 1.25 * reach * turned / (clear + haze) * thick * mix(0.75, 1.0, clamp(s * 6.0 + side, 0.0, 1.0));
        sky += vec3(0.022, 0.085, 0.300) * thick * clamp(s * 2.2 + 0.36, 0.0, 1.0) * exp(-clear * (0.6 / (max(s, 0.0) + 0.288)));
        // Below the horizon the sun still lights the high air for a while: twilight, gone with the sun 14 degrees down.
        float below = clamp(-s / 0.24, 0.0, 1.0);
        sky *= (1.0 - below) * (1.0 - below);
        vec3 dark = mix(vec3(0.0022, 0.0040, 0.0100), vec3(0.0110, 0.0185, 0.0370), pow(1.0 - up, 7.0));
        return sky + dark;
    }

    // How much of the air's own colour stands between the eye and a thing `dist` metres off. The
    // air is thicker low down, so high ground stands clear above valleys full of haze. `eye` and
    // `point` are metres above the sea; `visibility` is the distance, at the sea, at which about
    // two thirds of a thing is lost.
    float airBetween(float dist, float eye, float point, float visibility) {
        float mean = max(0.5 * (eye + point), 0.0);
        return 1.0 - exp(-dist * (0.22 + 0.78 * exp(-mean / 2600.0)) / visibility);
    }

    // From the scene's light to the screen: a film's curve (the ACES fit), so bright things roll
    // off instead of clipping and dark things keep their depth. Whatever must keep its exact
    // colour, the terrain warning's amber and red above all, is laid on after this.
    vec3 tone(vec3 x) {
        x *= 1.0;
        return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
    }
