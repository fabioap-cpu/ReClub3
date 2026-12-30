// MC3 Remaster. Coordinates are in the original 128x128 atlas, Y increasing
// downwards. Face and black keyline have independent draws and UVs. Rebuild
// them from the same analytic stroke before the game's tint/alpha blending.
//
//  1/2   spaceout-bold_00     clock, lap counter and position
//  3/4   spaceout-bold_01     capitals A-S
//  5/6   fe_font_01_pal_00    segmented speed 0-7
//  7/8   fe_font_01_pal_01    segmented speed 8-9
//  9/10  spaceout-bold_02     capitals T-Z
// No atlas sample enters a reconstructed stroke.

float htRect4(float2 p, float4 b, float4 corners)
{
    float2 q = p - 0.5 * (b.xy + b.zw);
    float2 row = q.y < 0 ? corners.xy : corners.wz;
    float r = q.x < 0 ? row.x : row.y;
    float2 e = abs(q) - 0.5 * (b.zw - b.xy) + r;
    return min(max(e.x, e.y), 0.0) + length(max(e, 0.0)) - r;
}

float htRect(float2 p, float l, float t, float r, float b, float radius)
{
    return htRect4(p, float4(l,t,r,b), radius.xxxx);
}

// A clipped slant with horizontal terminals. Width is measured across a row.
float htSlash(float2 p, float x0, float x1, float top, float bottom, float width)
{
    float slope = (x1 - x0) / (bottom - top);
    float across = (abs(p.x - x0 - slope * (p.y - top)) - 0.5 * width)
                   * rsqrt(1.0 + slope * slope);
    float along = max(top - p.y, p.y - bottom);
    return min(max(across, along), 0.0) + length(max(float2(across, along), 0.0));
}

float htRing(float2 p, float l, float t, float r, float b)
{
    return max(htRect(p,l,t,r,b,6.35),
              -htRect(p,l+4.85,t+4.23,r-4.85,b-4.23,2.85));
}

float htLap(float2 p)
{
    // LAP is one five-pixel ligature on the clock sheet.
    float l = min(htRect(p,56.74,16,59.52,21,0), htRect(p,56.74,19.84,65.62,21,0));
    float a = min(htSlash(p,72.94,68.12,16,21,3.54), htSlash(p,74.9,79.7,16,21,3.54));
    a = min(a,htRect(p,70,18.55,77.85,20,0));
    float stem = htRect(p,83,16,85.8,21,0);
    float bowl = max(htRect(p,83,16,94,19.63,1.58),-htRect(p,85.6,17.18,91.3,18.19,.47));
    return min(min(l,a),min(stem,bowl));
}

float htClockSigns(float2 p)
{
    // Exclamation, quotes, ordinal TH, LAP, and the split parentheses.
    float d = min(htRect(p,2.55,2.5,7.4,15,.16), htRect(p,2.55,17,7.4,21.5,.1));
    float2 q = float2(abs(p.x - 16.25),p.y);
    d = min(d,htRect(q,.8,2.5,3.8,8.7,.67));
    d = min(d,htRect(p,25.25,6,36.75,7.38,.05));
    d = min(d,htRect(p,29.72,6,32.51,10.96,.04));
    d = min(d,htRect(p,38.28,6,41,10.9,.05));
    d = min(d,htRect(p,47.06,6,49.75,10.9,.05));
    d = min(d,htRect(p,40,7.76,48.2,9.12,0));
    d = min(d,htLap(p));
    float paren = max(htRect(p,105.03,2,124.47,25.67,6),
                     -htRect(p,109.04,5.86,120.48,21.71,2.41));
    return min(d,max(paren,-htRect(p,112.45,0,117.04,30,0)));
}

float htClockStart(float2 p)
{
    float d = min(htRect(p,2,38,14,41.92,.1), htRect(p,6.04,33.72,9.96,45.68,.1));
    float comma = htRect4(p,float4(19.05,33,24.45,43.32),float4(0,0,3.68,0));
    comma = max(comma,-htRect(p,17,38.28,21.08,40.46,.86));
    d = min(d,min(comma,htRect(p,18.3,40.44,21.45,43.26,.33)));
    d = min(d,htRect(p,29,33,40.46,36.94,.09));
    d = min(d,htRect(p,45,33,50.47,37.46,.12));
    d = min(d,htSlash(p,63.15,56.84,33.52,56,3.45));
    d = min(d,htRing(p,69.52,33.51,91,52.48));
    float flag = htSlash(p,106.24,98.78,33.51,41.41,5.15);
    // Cut the lower tip of the flag on the one.
    flag = max(flag, (1.03*(p.y-39.2) - (p.x-97.3)) * .69);
    float one = min(flag,htRect(p,105.1,33.51,110,52.49,.12));
    return min(d,one);
}

float htTwo(float2 p)
{
    float cap = htRect4(p,float4(2.51,60.48,23.5,72.94),float4(6,5.58,4.9,.6));
    float opening = htRect(p,7.24,64.38,18.69,69.03,2.2);
    cap = max(cap,-opening);
    cap = max(cap,-htRect(p,0,67.63,11.4,74,.1));
    float foot = htRect4(p,float4(2.27,69,18,79.5),float4(5.75,.6,.35,.32));
    foot = max(foot,-htRect4(p,float4(7.13,72.91,22,82),float4(2.56,0,0,0)));
    return min(min(cap,foot),htRect(p,2.3,75.61,23.47,79.51,.18));
}

float htThree(float2 p)
{
    float upper = htRect(p,28,60.48,49,71.21,5.04);
    upper = max(upper,-htRect(p,32.55,64.38,44.1,68.08,1.84));
    float lower = htRect(p,28,68.86,49,79.51,4.72);
    lower = max(lower,-htRect(p,32.58,71.89,44.12,75.65,1.86));
    float d = min(upper,lower);
    d = max(d,-htRect(p,26,66.58,36,74.02,0));
    return min(d,htRect(p,36,68,43.09,71.92,.04));
}

float htFour(float2 p)
{
    float upright = htRect(p,67.16,60.48,71.97,79.48,.21);
    float diagonal = htSlash(p,69.14,53.35,60.48,71.86,7.02);
    diagonal = max(diagonal,max(53-p.x,p.x-71.95));
    return min(min(upright,diagonal),htRect(p,53,71.57,74.74,75.53,.2));
}

float htFive(float2 p)
{
    float d = htRect4(p,float4(80.03,66.51,101,79.49),float4(.12,5.25,5.4,5.4));
    d = max(d,-htRect4(p,float4(83.99,70.42,96.11,75.64),float4(.65,2.46,2.51,1.82)));
    d = max(d,-htRect(p,76,71.36,88,74.1,0));
    d = min(d,htRect(p,80.03,60.5,84.86,71.29,.21));
    return min(d,htRect(p,80.03,60.5,100,63.96,.15));
}

float htSix(float2 p)
{
    float d = htRect4(p,float4(2.52,84.5,24,104),float4(6,5.2,5.14,5.14));
    d = max(d,-htRect(p,7.36,88.43,19.46,93.72,2.5));
    d = max(d,-htRect(p,15.23,89.87,26,95.67,.17));
    d = min(d,htRect(p,2.69,91.56,24,104,5.26));
    return max(d,-htRect(p,7.32,95.48,19.23,100.04,2.21));
}

float htSeven(float2 p)
{
    float diagonal = htSlash(p,48.97,34.34,86.25,103.51,6.18);
    return min(htRect(p,28.52,84.49,50.34,88.42,.19),max(diagonal,p.x-50.34));
}

float htEight(float2 p)
{
    float d = min(htRect(p,55.48,84.51,77,95.03,4.82),
                  htRect(p,55.48,93.15,77,103.51,4.81));
    d = max(d,-htRect(p,60.4,87.6,72.12,92.45,2.38));
    return max(d,-htRect(p,60.38,95.86,72.13,100.16,2.14));
}

float htNine(float2 p)
{
    float d = htRect(p,81.51,84.49,103,103.51,5.87);
    d = max(d,-htRect(p,85.88,95.32,98.17,100.02,2.15));
    d = max(d,-htRect(p,80,93,97.33,98.27,.14));
    d = min(d,htRect(p,81.51,84.49,102.91,97.33,5.3));
    return max(d,-htRect(p,86.38,88.48,98.18,93.44,2.47));
}

float htClock(float2 p)
{
    [branch] if (p.y < 29.5) return htClockSigns(p);
    [branch] if (p.y < 58) return htClockStart(p);
    [branch] if (p.y < 82) {
        if (p.x < 25.72) return htTwo(p);
        if (p.x < 51.01) return htThree(p);
        if (p.x < 77.14) return htFour(p);
        return htFive(p);
    }
    [branch] if (p.y > 106.1)
        return min(htRect(p,2.17,108.5,13.65,111.48,.1),htRect(p,2.17,114,13.65,117,.1));
    if (p.x < 26.3) return htSix(p);
    if (p.x < 52.89) return htSeven(p);
    if (p.x < 79.29) return htEight(p);
    if (p.x < 105) return htNine(p);
    return min(htRect(p,107,84.51,112.45,89,.1),htRect(p,107,93,112.45,97.51,.1));
}

float htQuestion(float2 p)
{
    float d = htRect(p,2.52,2.5,23.98,12.88,4.75);
    d = max(d,-htRect(p,7.44,6.42,19.1,9.28,1.35));
    d = max(d,-htRect(p,0,8.36,11.63,15.7,.1));
    float stem = htRect4(p,float4(9.07,9.25,14.58,15.59),float4(2.42,.3,.2,.17));
    return min(d,min(stem,htRect(p,9.07,17,14,21.5,.16)));
}

float htAt(float2 p)
{
    float outer = htRect4(p,float4(28,2.68,49.72,22.94),float4(6.76,6.76,.2,6.76));
    outer = max(outer,-htRect(p,32.46,7,45.55,18.42,2.95));
    outer = max(outer,-htRect(p,43.25,17.92,51,19.24,.15));
    float inner = htRect4(p,float4(33.27,8.13,44.66,17.81),float4(1.9,.05,.05,1.9));
    inner = max(inner,-htRect(p,37.28,11.44,40.69,14.74,.61));
    return min(min(inner,outer),htRect(p,42.15,15.53,47.48,17.77,.05));
}

float htA(float2 p)
{
    float d = min(htSlash(p,67.18,56.69,2.5,21.51,5.75),
                  htSlash(p,69.26,79.7,2.5,21.51,5.75));
    return min(d,htRect(p,60.89,13.07,75.12,17,.03));
}

float htB(float2 p)
{
    float upper = htRect4(p,float4(86,2.5,106.51,13.11),float4(.18,4.72,4.36,.1));
    float lower = htRect4(p,float4(86,10.43,107.51,21.51),float4(.1,4.52,4.86,.18));
    float d = max(min(upper,lower),-htRect4(p,float4(90.9,6.42,101.53,9.97),float4(.1,1.7,1.7,.1)));
    return max(d,-htRect4(p,float4(90.9,13.92,102.53,17.58),float4(.1,1.81,1.81,.1)));
}

float htC(float2 p)
{
    return max(htRing(p,2.53,27.5,25.49,46.51),-htRect(p,16,34.33,30,39.46,0));
}

float htD(float2 p)
{
    float d = htRect4(p,float4(30,27.5,52,46.5),float4(.14,6.24,6.24,.14));
    return max(d,-htRect4(p,float4(34.85,31.42,47.12,42.62),float4(.02,3.04,3.04,.02)));
}

float htEF(float2 p, bool foot)
{
    float d = htRect(p,0,27.5,4.8,46.5,.21);
    d = min(d,htRect(p,0,27.5,20,31.42,.16));
    d = min(d,htRect(p,.26,35,19.71,38.93,.16));
    if (foot) d = min(d,htRect(p,0,42.62,20,46.5,.16));
    return d;
}

float htG(float2 p)
{
    float d = max(htRing(p,2.54,51.5,25.5,70.5),-htRect(p,18.7,57.59,29,59.42,0));
    return min(d,htRect(p,13.62,59,25.42,62.91,.1));
}

float htH(float2 p)
{
    float d = min(htRect(p,30.54,51.5,35.42,70.52,.17),htRect(p,47.16,51.5,52,70.5,.17));
    return min(d,htRect(p,34,59,48,62.92,.1));
}

float htJ(float2 p)
{
    float outer = htRect4(p,float4(65,51.5,84.51,70.48),float4(0,.15,6,6));
    float opening = htRect4(p,float4(69.7,49,79.64,66.45),float4(0,0,2.71,2.71));
    return max(max(outer,-opening),-htRect(p,64,48,77,62.25,.04));
}

float htK(float2 p)
{
    float d = htRect(p,89,51.52,93.89,70.53,.1);
    float upper = htSlash(p,108.44,95.11,51.52,61.93,6.91);
    float lower = htSlash(p,96.32,108.13,59.39,70.5,6.14);
    return min(min(d,htRect(p,93,59,99,62.88,0)),min(upper,lower));
}

float htM(float2 p)
{
    float d = min(htRect(p,23,75.51,27.91,94.51,.1), htRect(p,48.59,75.51,53.51,94.51,.1));
    d = min(d,htSlash(p,27.58,38.3,75.51,94.51,5.65));
    return min(d,htSlash(p,48.96,38.22,75.51,94.51,5.65));
}

float htN(float2 p)
{
    float d = min(htRect(p,58,75.51,62.89,94.51,.1),htRect(p,76.12,75.51,81,94.51,.1));
    return min(d,htSlash(p,62,77.82,75.51,94.51,6.45));
}

float htP(float2 p)
{
    float d = htRect4(p,float4(2.52,99.5,23,113.32),float4(.15,5.91,5.91,.04));
    d = max(d,-htRect4(p,float4(7.39,104.28,18,108.53),float4(.06,2.07,2.07,.06)));
    return min(d,htRect(p,2.52,99.5,7.39,118.5,.15));
}

float htQ(float2 p)
{
    float d = htRing(p,27.52,99.51,50.51,118.5);
    float2 q = p - float2(45.06,113.15);
    q = float2(dot(q,float2(.8,.6)),dot(q,float2(-.6,.8)));
    return min(d,htRect(q,-7.76,-2.14,7.95,2.14,.12));
}

float htR(float2 p)
{
    float d = htRect4(p,float4(57,99.5,78.53,113.48),float4(.1,5.65,5.65,.05));
    d = max(d,-htRect4(p,float4(61.91,103.41,73.54,108.56),float4(.09,2.32,2.32,.09)));
    d = min(d,htRect(p,57,99.5,61.91,118.5,.1));
    return min(d,htRect4(p,float4(74,110.85,78.92,118.5),float4(.4,4.6,.1,.1)));
}

float htS(float2 p)
{
    float d = htRect(p,83.52,99.5,106,110.82,5.1);
    d = max(d,-htRect(p,88.36,103.43,101.18,106.91,1.7));
    d = max(d,-htRect(p,96.77,105.45,109,112,.09));
    float lower = htRect(p,83.52,106.92,106,118.51,5.1);
    lower = max(lower,-htRect(p,88.33,110.78,101.07,114.6,1.88));
    lower = max(lower,-htRect(p,81,104,93.11,113.45,.11));
    return min(d,lower);
}

float htCapitals(float2 p)
{
    [branch] if (p.y < 24.9) {
        if (p.x < 26) return htQuestion(p);
        if (p.x < 52.15) return htAt(p);
        if (p.x < 83.8) return htA(p);
        return htB(p);
    }
    [branch] if (p.y < 49) {
        if (p.x < 27.77) return htC(p);
        if (p.x < 54) return htD(p);
        if (p.x < 78) return htEF(p-float2(56,0),true);
        return htEF(p-float2(80,0),false);
    }
    [branch] if (p.y < 73) {
        if (p.x < 28) return htG(p);
        if (p.x < 54) return htH(p);
        if (p.x < 63) return htRect(p,56.1,51.5,61,70.5,.14);
        if (p.x < 86.8) return htJ(p);
        return htK(p);
    }
    [branch] if (p.y < 97) {
        if (p.x < 21) return min(htRect(p,2,75.5,6.74,94.5,.16),htRect(p,2,90.59,18.45,94.5,.11));
        if (p.x < 55.74) return htM(p);
        if (p.x < 83.21) return htN(p);
        return htRing(p,85.53,75.51,108.49,94.51);
    }
    if (p.x < 25.25) return htP(p);
    if (p.x < 54.45) return htQ(p);
    if (p.x < 80.99) return htR(p);
    return htS(p);
}

float htTail(float2 p)
{
    if (p.y < 24) {
        // T U V W
        if (p.x < 26)
            return min(htRect(p,2.48,2.49,23.98,6.4,.15),htRect(p,10.62,2.49,15.5,21.5,.15));
        if (p.x < 53) {
            float outer = htRect4(p,float4(28.53,2.5,51,21.5),float4(.15,.15,6.14,6.14));
            return max(outer,-htRect4(p,float4(33.4,0,46.1,17.29),float4(0,0,2.7,2.7)));
        }
        if (p.x < 85)
            return min(htSlash(p,58.33,68.18,2.5,21.5,5.59),htSlash(p,79.66,69.83,2.5,21.5,5.59));
        float2 w = float2(abs(p.x-106.9),p.y);
        return min(htSlash(w,16.96,9.35,2.5,21.5,5.05),htSlash(w,.09,7.23,2.5,21.5,5.03));
    }
    // X Y Z and underscore.
    if (p.x < 32)
        return min(htSlash(p,6.44,25.89,26.5,45.5,6.22),htSlash(p,25.51,5.76,26.5,45.5,6.22));
    if (p.x < 61) {
        float d = min(htSlash(p,37.35,46.7,26.5,38.25,5.89),htSlash(p,56.11,46.74,26.5,38.25,5.89));
        return min(d,htRect(p,44.24,36.59,49.19,45.5,.16));
    }
    if (p.x < 88) {
        float d = min(htRect(p,63,26.5,85.5,30.46,.11),htRect(p,63,41.59,85.5,45.5,.11));
        return min(d,max(htSlash(p,84,64.63,28.17,43.84,7),max(63-p.x,p.x-85.5)));
    }
    return htRect(p,90,26.5,105.49,30,.1);
}

// Slanted seven-segment speedometer. Its white phosphor peaks at
// alpha 198/255, unlike the completely opaque race typeface.
float htSpeedSide(float2 p, float x, float y)
{
    float2 q = p - float2(x,y);
    q.x += .347 * q.y;
    float2 e = abs(q);
    float d = max(e.x - 3.18, e.y - 4.83);
    return max(d, (e.y + .346 * e.x - 4.87) * .945);
}

float htSpeedBar(float2 p, float x1, float x2, float y)
{
    float2 e = abs(p - float2(.5*(x1+x2),y));
    return max(e.y - 1.07, (e.x + e.y*3.15 - .5*(x2-x1)) * .307);
}

float htSpeed(float2 p, bool finalPage)
{
    uint row = finalPage ? 0u : (uint)clamp(floor(p.y / 27.0),0.0,3.0);
    uint column = p.x < (finalPage ? 54 : 52.75) ? 0u : 1u;
    uint digit = finalPage ? 8u+column : 2u*row+column;

    // Right hand digits are packed against the advance of the left one.
    float offset = 0;
    if (digit == 1) offset = 35;
    if (digit == 3) offset = 49;
    if (digit == 4) { offset = -3.02; p.y += 2; }
    if (digit == 5) offset = 50;
    if (digit == 6 || digit == 8) offset = .86;
    if (digit == 7) offset = 42.96;
    if (digit == 9) offset = 50.86;
    p -= float2(offset,27.0*row);
    float d = 100;
    if (digit != 1 && digit != 4) d = htSpeedBar(p,12.4,47.49,3.92);
    if (digit != 1 && digit != 4 && digit != 7) d = min(d,htSpeedBar(p,5.25,40.31,23.96));
    if (digit != 0 && digit != 1 && digit != 7) {
        float mid = min(htSpeedBar(p,9,27.12,13.83),htSpeedBar(p,26.64,43.45,13.83));
        d = min(d,mid);
    }
    if (digit == 0 || digit == 4 || digit == 5 || digit == 6 || digit == 8 || digit == 9)
        d = min(d,htSpeedSide(p,10.15,8.88));
    if (digit != 5 && digit != 6) d = min(d,htSpeedSide(p,45.67,8.88));
    if (digit == 0 || digit == 2 || digit == 6 || digit == 8)
        d = min(d,htSpeedSide(p,6.62,18.86));
    if (digit != 2) d = min(d,htSpeedSide(p,42.07,18.86));
    return d;
}

float4 BakeType(Input v) : SV_Target
{
    float2 p = v.uv * texels;
    bool shadow = (kind & 1u) == 0u;
    bool seven = kind >= 5u && kind <= 8u;
    float d;
    [branch] if (kind == 1u || kind == 2u) d = htClock(p);
    else if (kind == 3u || kind == 4u) d = htCapitals(p);
    else if (seven) d = htSpeed(p,kind >= 7u);
    else if ((kind == 9u || kind == 10u) && p.y < 48) d = htTail(p);
    else return glyphContour(p);
    if (shadow) d -= seven ? 1.92 : 2.17;
    float alpha = saturate(.5 - d * max(1.0, float(scale)));
    if (shadow) return float4(0,0,0,alpha);
    float ink = (seven ? 247.0 : 253.0) / 255.0;
    return float4(ink.xxx, alpha * (seven ? 198.0 / 255.0 : 1.0));
}
