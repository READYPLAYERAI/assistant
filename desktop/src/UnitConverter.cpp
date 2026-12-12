#include "UnitConverter.h"

#include <QVector>

#include <cmath>

namespace {

struct UnitDef {
    QString category;
    QString canonical;
    QStringList aliases;   // must include `canonical` itself
    double factor;         // base units per 1 of this unit
    double offset;         // only non-zero for temperature
};

const QVector<UnitDef> &unitTable()
{
    static const QVector<UnitDef> table = {
        // length
        {QStringLiteral("length"), QStringLiteral("m"), {QStringLiteral("m"), QStringLiteral("metre"), QStringLiteral("metres"), QStringLiteral("meter"), QStringLiteral("meters")}, 1.0, 0.0},
        {QStringLiteral("length"), QStringLiteral("km"), {QStringLiteral("km"), QStringLiteral("kilometre"), QStringLiteral("kilometres"), QStringLiteral("kilometer"), QStringLiteral("kilometers")}, 1000.0, 0.0},
        {QStringLiteral("length"), QStringLiteral("cm"), {QStringLiteral("cm"), QStringLiteral("centimetre"), QStringLiteral("centimetres"), QStringLiteral("centimeter"), QStringLiteral("centimeters")}, 0.01, 0.0},
        {QStringLiteral("length"), QStringLiteral("mm"), {QStringLiteral("mm"), QStringLiteral("millimetre"), QStringLiteral("millimetres"), QStringLiteral("millimeter"), QStringLiteral("millimeters")}, 0.001, 0.0},
        {QStringLiteral("length"), QStringLiteral("um"), {QStringLiteral("um"), QStringLiteral("µm"), QStringLiteral("μm"), QStringLiteral("micron"), QStringLiteral("microns"), QStringLiteral("micrometre"), QStringLiteral("micrometres")}, 1e-6, 0.0},
        {QStringLiteral("length"), QStringLiteral("nm"), {QStringLiteral("nm"), QStringLiteral("nanometre"), QStringLiteral("nanometres"), QStringLiteral("nanometer"), QStringLiteral("nanometers")}, 1e-9, 0.0},
        {QStringLiteral("length"), QStringLiteral("mi"), {QStringLiteral("mi"), QStringLiteral("mile"), QStringLiteral("miles")}, 1609.344, 0.0},
        {QStringLiteral("length"), QStringLiteral("yd"), {QStringLiteral("yd"), QStringLiteral("yard"), QStringLiteral("yards")}, 0.9144, 0.0},
        {QStringLiteral("length"), QStringLiteral("ft"), {QStringLiteral("ft"), QStringLiteral("foot"), QStringLiteral("feet")}, 0.3048, 0.0},
        {QStringLiteral("length"), QStringLiteral("in"), {QStringLiteral("in"), QStringLiteral("inch"), QStringLiteral("inches")}, 0.0254, 0.0},
        {QStringLiteral("length"), QStringLiteral("nmi"), {QStringLiteral("nmi"), QStringLiteral("nautical_mile"), QStringLiteral("nautical_miles")}, 1852.0, 0.0},
        {QStringLiteral("length"), QStringLiteral("au"), {QStringLiteral("au"), QStringLiteral("astronomical_unit"), QStringLiteral("astronomical_units")}, 149597870700.0, 0.0},
        {QStringLiteral("length"), QStringLiteral("ly"), {QStringLiteral("ly"), QStringLiteral("lightyear"), QStringLiteral("light_year"), QStringLiteral("light_years")}, 9460730472580800.0, 0.0},

        // mass
        {QStringLiteral("mass"), QStringLiteral("kg"), {QStringLiteral("kg"), QStringLiteral("kilogram"), QStringLiteral("kilograms"), QStringLiteral("kilogramme"), QStringLiteral("kilogrammes")}, 1.0, 0.0},
        {QStringLiteral("mass"), QStringLiteral("g"), {QStringLiteral("g"), QStringLiteral("gram"), QStringLiteral("grams"), QStringLiteral("gramme"), QStringLiteral("grammes")}, 0.001, 0.0},
        {QStringLiteral("mass"), QStringLiteral("mg"), {QStringLiteral("mg"), QStringLiteral("milligram"), QStringLiteral("milligrams")}, 1e-6, 0.0},
        {QStringLiteral("mass"), QStringLiteral("ug"), {QStringLiteral("ug"), QStringLiteral("µg"), QStringLiteral("μg"), QStringLiteral("microgram"), QStringLiteral("micrograms")}, 1e-9, 0.0},
        {QStringLiteral("mass"), QStringLiteral("t"), {QStringLiteral("t"), QStringLiteral("tonne"), QStringLiteral("tonnes"), QStringLiteral("metric_ton"), QStringLiteral("metric_tons")}, 1000.0, 0.0},
        {QStringLiteral("mass"), QStringLiteral("lb"), {QStringLiteral("lb"), QStringLiteral("lbs"), QStringLiteral("pound"), QStringLiteral("pounds")}, 0.45359237, 0.0},
        {QStringLiteral("mass"), QStringLiteral("oz"), {QStringLiteral("oz"), QStringLiteral("ounce"), QStringLiteral("ounces")}, 0.028349523125, 0.0},
        {QStringLiteral("mass"), QStringLiteral("st"), {QStringLiteral("st"), QStringLiteral("stone"), QStringLiteral("stones")}, 6.35029318, 0.0},
        {QStringLiteral("mass"), QStringLiteral("short_ton"), {QStringLiteral("short_ton"), QStringLiteral("us_ton"), QStringLiteral("short_tons")}, 907.18474, 0.0},
        {QStringLiteral("mass"), QStringLiteral("long_ton"), {QStringLiteral("long_ton"), QStringLiteral("imperial_ton"), QStringLiteral("long_tons")}, 1016.0469088, 0.0},
        {QStringLiteral("mass"), QStringLiteral("ct"), {QStringLiteral("ct"), QStringLiteral("carat"), QStringLiteral("carats")}, 0.0002, 0.0},

        // temperature
        {QStringLiteral("temperature"), QStringLiteral("c"), {QStringLiteral("c"), QStringLiteral("°c"), QStringLiteral("celsius"), QStringLiteral("centigrade")}, 1.0, 273.15},
        {QStringLiteral("temperature"), QStringLiteral("f"), {QStringLiteral("f"), QStringLiteral("°f"), QStringLiteral("fahrenheit")}, 0.5555555555555556, 255.3722222222222},
        {QStringLiteral("temperature"), QStringLiteral("k"), {QStringLiteral("k"), QStringLiteral("kelvin")}, 1.0, 0.0},
        {QStringLiteral("temperature"), QStringLiteral("r"), {QStringLiteral("r"), QStringLiteral("rankine")}, 0.5555555555555556, 0.0},

        // volume
        {QStringLiteral("volume"), QStringLiteral("l"), {QStringLiteral("l"), QStringLiteral("litre"), QStringLiteral("litres"), QStringLiteral("liter"), QStringLiteral("liters")}, 1.0, 0.0},
        {QStringLiteral("volume"), QStringLiteral("ml"), {QStringLiteral("ml"), QStringLiteral("millilitre"), QStringLiteral("millilitres"), QStringLiteral("milliliter"), QStringLiteral("milliliters")}, 0.001, 0.0},
        {QStringLiteral("volume"), QStringLiteral("cl"), {QStringLiteral("cl"), QStringLiteral("centilitre"), QStringLiteral("centilitres"), QStringLiteral("centiliter"), QStringLiteral("centiliters")}, 0.01, 0.0},
        {QStringLiteral("volume"), QStringLiteral("dl"), {QStringLiteral("dl"), QStringLiteral("decilitre"), QStringLiteral("decilitres"), QStringLiteral("deciliter"), QStringLiteral("deciliters")}, 0.1, 0.0},
        {QStringLiteral("volume"), QStringLiteral("m3"), {QStringLiteral("m3"), QStringLiteral("cubic_metre"), QStringLiteral("cubic_metres"), QStringLiteral("cubic_meter"), QStringLiteral("cubic_meters")}, 1000.0, 0.0},
        {QStringLiteral("volume"), QStringLiteral("cm3"), {QStringLiteral("cm3"), QStringLiteral("cubic_centimetre"), QStringLiteral("cubic_centimetres"), QStringLiteral("cc")}, 0.001, 0.0},
        {QStringLiteral("volume"), QStringLiteral("mm3"), {QStringLiteral("mm3"), QStringLiteral("cubic_millimetre"), QStringLiteral("cubic_millimetres")}, 1e-6, 0.0},
        {QStringLiteral("volume"), QStringLiteral("ft3"), {QStringLiteral("ft3"), QStringLiteral("cubic_foot"), QStringLiteral("cubic_feet")}, 28.316846592, 0.0},
        {QStringLiteral("volume"), QStringLiteral("in3"), {QStringLiteral("in3"), QStringLiteral("cubic_inch"), QStringLiteral("cubic_inches")}, 0.016387064, 0.0},
        {QStringLiteral("volume"), QStringLiteral("yd3"), {QStringLiteral("yd3"), QStringLiteral("cubic_yard"), QStringLiteral("cubic_yards")}, 764.554857984, 0.0},
        {QStringLiteral("volume"), QStringLiteral("gal"), {QStringLiteral("gal"), QStringLiteral("gallon"), QStringLiteral("gallons"), QStringLiteral("us_gallon"), QStringLiteral("us_gallons")}, 3.785411784, 0.0},
        {QStringLiteral("volume"), QStringLiteral("qt"), {QStringLiteral("qt"), QStringLiteral("quart"), QStringLiteral("quarts")}, 0.946352946, 0.0},
        {QStringLiteral("volume"), QStringLiteral("pt"), {QStringLiteral("pt"), QStringLiteral("pint"), QStringLiteral("pints")}, 0.473176473, 0.0},
        {QStringLiteral("volume"), QStringLiteral("cup"), {QStringLiteral("cup"), QStringLiteral("cups")}, 0.2365882365, 0.0},
        {QStringLiteral("volume"), QStringLiteral("floz"), {QStringLiteral("floz"), QStringLiteral("fluid_ounce"), QStringLiteral("fluid_ounces"), QStringLiteral("fl_oz")}, 0.0295735295625, 0.0},
        {QStringLiteral("volume"), QStringLiteral("tbsp"), {QStringLiteral("tbsp"), QStringLiteral("tablespoon"), QStringLiteral("tablespoons")}, 0.01478676478125, 0.0},
        {QStringLiteral("volume"), QStringLiteral("tsp"), {QStringLiteral("tsp"), QStringLiteral("teaspoon"), QStringLiteral("teaspoons")}, 0.00492892159375, 0.0},
        {QStringLiteral("volume"), QStringLiteral("gal_imp"), {QStringLiteral("gal_imp"), QStringLiteral("imperial_gallon"), QStringLiteral("imperial_gallons")}, 4.54609, 0.0},
        {QStringLiteral("volume"), QStringLiteral("floz_imp"), {QStringLiteral("floz_imp"), QStringLiteral("imperial_fluid_ounce"), QStringLiteral("imperial_fluid_ounces")}, 0.0284130625, 0.0},
        {QStringLiteral("volume"), QStringLiteral("bbl"), {QStringLiteral("bbl"), QStringLiteral("barrel"), QStringLiteral("barrels")}, 158.987294928, 0.0},

        // area
        {QStringLiteral("area"), QStringLiteral("m2"), {QStringLiteral("m2"), QStringLiteral("square_metre"), QStringLiteral("square_metres"), QStringLiteral("square_meter"), QStringLiteral("square_meters")}, 1.0, 0.0},
        {QStringLiteral("area"), QStringLiteral("km2"), {QStringLiteral("km2"), QStringLiteral("square_kilometre"), QStringLiteral("square_kilometres")}, 1e6, 0.0},
        {QStringLiteral("area"), QStringLiteral("cm2"), {QStringLiteral("cm2"), QStringLiteral("square_centimetre"), QStringLiteral("square_centimetres")}, 1e-4, 0.0},
        {QStringLiteral("area"), QStringLiteral("mm2"), {QStringLiteral("mm2"), QStringLiteral("square_millimetre"), QStringLiteral("square_millimetres")}, 1e-6, 0.0},
        {QStringLiteral("area"), QStringLiteral("ha"), {QStringLiteral("ha"), QStringLiteral("hectare"), QStringLiteral("hectares")}, 10000.0, 0.0},
        {QStringLiteral("area"), QStringLiteral("acre"), {QStringLiteral("acre"), QStringLiteral("acres")}, 4046.8564224, 0.0},
        {QStringLiteral("area"), QStringLiteral("ft2"), {QStringLiteral("ft2"), QStringLiteral("square_foot"), QStringLiteral("square_feet")}, 0.09290304, 0.0},
        {QStringLiteral("area"), QStringLiteral("in2"), {QStringLiteral("in2"), QStringLiteral("square_inch"), QStringLiteral("square_inches")}, 0.00064516, 0.0},
        {QStringLiteral("area"), QStringLiteral("yd2"), {QStringLiteral("yd2"), QStringLiteral("square_yard"), QStringLiteral("square_yards")}, 0.83612736, 0.0},
        {QStringLiteral("area"), QStringLiteral("mi2"), {QStringLiteral("mi2"), QStringLiteral("square_mile"), QStringLiteral("square_miles")}, 2589988.110336, 0.0},

        // speed
        {QStringLiteral("speed"), QStringLiteral("mps"), {QStringLiteral("mps"), QStringLiteral("m/s"), QStringLiteral("m_per_s"), QStringLiteral("metre_per_second"), QStringLiteral("metres_per_second")}, 1.0, 0.0},
        {QStringLiteral("speed"), QStringLiteral("kph"), {QStringLiteral("kph"), QStringLiteral("kmh"), QStringLiteral("km/h"), QStringLiteral("km_per_h"), QStringLiteral("kilometre_per_hour"), QStringLiteral("kilometres_per_hour")}, 0.2777777777777778, 0.0},
        {QStringLiteral("speed"), QStringLiteral("mph"), {QStringLiteral("mph"), QStringLiteral("miles_per_hour"), QStringLiteral("mile_per_hour")}, 0.44704, 0.0},
        {QStringLiteral("speed"), QStringLiteral("knot"), {QStringLiteral("knot"), QStringLiteral("knots"), QStringLiteral("kn")}, 0.5144444444444445, 0.0},
        {QStringLiteral("speed"), QStringLiteral("fps"), {QStringLiteral("fps"), QStringLiteral("ft/s"), QStringLiteral("ft_per_s"), QStringLiteral("feet_per_second")}, 0.3048, 0.0},

        // pressure
        {QStringLiteral("pressure"), QStringLiteral("pa"), {QStringLiteral("pa"), QStringLiteral("pascal"), QStringLiteral("pascals")}, 1.0, 0.0},
        {QStringLiteral("pressure"), QStringLiteral("kpa"), {QStringLiteral("kpa"), QStringLiteral("kilopascal"), QStringLiteral("kilopascals")}, 1000.0, 0.0},
        {QStringLiteral("pressure"), QStringLiteral("mpa"), {QStringLiteral("mpa"), QStringLiteral("megapascal"), QStringLiteral("megapascals")}, 1e6, 0.0},
        {QStringLiteral("pressure"), QStringLiteral("bar"), {QStringLiteral("bar"), QStringLiteral("bars")}, 100000.0, 0.0},
        {QStringLiteral("pressure"), QStringLiteral("mbar"), {QStringLiteral("mbar"), QStringLiteral("millibar"), QStringLiteral("millibars")}, 100.0, 0.0},
        {QStringLiteral("pressure"), QStringLiteral("psi"), {QStringLiteral("psi"), QStringLiteral("pounds_per_square_inch")}, 6894.757293168, 0.0},
        {QStringLiteral("pressure"), QStringLiteral("atm"), {QStringLiteral("atm"), QStringLiteral("atmosphere"), QStringLiteral("atmospheres")}, 101325.0, 0.0},
        {QStringLiteral("pressure"), QStringLiteral("torr"), {QStringLiteral("torr")}, 133.322368421, 0.0},
        {QStringLiteral("pressure"), QStringLiteral("mmhg"), {QStringLiteral("mmhg"), QStringLiteral("mm_hg")}, 133.322387415, 0.0},

        // energy
        {QStringLiteral("energy"), QStringLiteral("j"), {QStringLiteral("j"), QStringLiteral("joule"), QStringLiteral("joules")}, 1.0, 0.0},
        {QStringLiteral("energy"), QStringLiteral("kj"), {QStringLiteral("kj"), QStringLiteral("kilojoule"), QStringLiteral("kilojoules")}, 1000.0, 0.0},
        {QStringLiteral("energy"), QStringLiteral("mj"), {QStringLiteral("mj"), QStringLiteral("megajoule"), QStringLiteral("megajoules")}, 1e6, 0.0},
        {QStringLiteral("energy"), QStringLiteral("cal"), {QStringLiteral("cal"), QStringLiteral("calorie"), QStringLiteral("calories")}, 4.184, 0.0},
        {QStringLiteral("energy"), QStringLiteral("kcal"), {QStringLiteral("kcal"), QStringLiteral("kilocalorie"), QStringLiteral("kilocalories")}, 4184.0, 0.0},
        {QStringLiteral("energy"), QStringLiteral("wh"), {QStringLiteral("wh"), QStringLiteral("watt_hour"), QStringLiteral("watt_hours")}, 3600.0, 0.0},
        {QStringLiteral("energy"), QStringLiteral("kwh"), {QStringLiteral("kwh"), QStringLiteral("kilowatt_hour"), QStringLiteral("kilowatt_hours")}, 3.6e6, 0.0},
        {QStringLiteral("energy"), QStringLiteral("ev"), {QStringLiteral("ev"), QStringLiteral("electronvolt"), QStringLiteral("electronvolts"), QStringLiteral("electron_volt")}, 1.602176634e-19, 0.0},
        {QStringLiteral("energy"), QStringLiteral("btu"), {QStringLiteral("btu"), QStringLiteral("btus")}, 1055.05585262, 0.0},
        {QStringLiteral("energy"), QStringLiteral("ftlb"), {QStringLiteral("ftlb"), QStringLiteral("foot_pound"), QStringLiteral("foot_pounds"), QStringLiteral("ft_lb")}, 1.3558179483314, 0.0},

        // power
        {QStringLiteral("power"), QStringLiteral("w"), {QStringLiteral("w"), QStringLiteral("watt"), QStringLiteral("watts")}, 1.0, 0.0},
        {QStringLiteral("power"), QStringLiteral("kw"), {QStringLiteral("kw"), QStringLiteral("kilowatt"), QStringLiteral("kilowatts")}, 1000.0, 0.0},
        {QStringLiteral("power"), QStringLiteral("mw"), {QStringLiteral("mw"), QStringLiteral("megawatt"), QStringLiteral("megawatts")}, 1e6, 0.0},
        {QStringLiteral("power"), QStringLiteral("milliwatt"), {QStringLiteral("milliwatt"), QStringLiteral("milliwatts")}, 0.001, 0.0},
        {QStringLiteral("power"), QStringLiteral("hp"), {QStringLiteral("hp"), QStringLiteral("horsepower")}, 745.6998715823, 0.0},
        {QStringLiteral("power"), QStringLiteral("ps"), {QStringLiteral("ps"), QStringLiteral("metric_horsepower")}, 735.49875, 0.0},
        {QStringLiteral("power"), QStringLiteral("btu_h"), {QStringLiteral("btu_h"), QStringLiteral("btu/h"), QStringLiteral("btu_per_hour")}, 0.2930710701722, 0.0},

        // time
        {QStringLiteral("time"), QStringLiteral("s"), {QStringLiteral("s"), QStringLiteral("sec"), QStringLiteral("second"), QStringLiteral("seconds")}, 1.0, 0.0},
        {QStringLiteral("time"), QStringLiteral("ms"), {QStringLiteral("ms"), QStringLiteral("millisecond"), QStringLiteral("milliseconds")}, 0.001, 0.0},
        {QStringLiteral("time"), QStringLiteral("us"), {QStringLiteral("us"), QStringLiteral("µs"), QStringLiteral("μs"), QStringLiteral("microsecond"), QStringLiteral("microseconds")}, 1e-6, 0.0},
        {QStringLiteral("time"), QStringLiteral("ns"), {QStringLiteral("ns"), QStringLiteral("nanosecond"), QStringLiteral("nanoseconds")}, 1e-9, 0.0},
        {QStringLiteral("time"), QStringLiteral("min"), {QStringLiteral("min"), QStringLiteral("minute"), QStringLiteral("minutes"), QStringLiteral("mins")}, 60.0, 0.0},
        {QStringLiteral("time"), QStringLiteral("h"), {QStringLiteral("h"), QStringLiteral("hr"), QStringLiteral("hrs"), QStringLiteral("hour"), QStringLiteral("hours")}, 3600.0, 0.0},
        {QStringLiteral("time"), QStringLiteral("day"), {QStringLiteral("day"), QStringLiteral("days")}, 86400.0, 0.0},
        {QStringLiteral("time"), QStringLiteral("week"), {QStringLiteral("week"), QStringLiteral("weeks")}, 604800.0, 0.0},
        {QStringLiteral("time"), QStringLiteral("month"), {QStringLiteral("month"), QStringLiteral("months")}, 2629800.0, 0.0},
        {QStringLiteral("time"), QStringLiteral("year"), {QStringLiteral("year"), QStringLiteral("years"), QStringLiteral("yr")}, 31557600.0, 0.0},

        // data
        {QStringLiteral("data"), QStringLiteral("bit"), {QStringLiteral("bit"), QStringLiteral("bits")}, 1.0, 0.0},
        {QStringLiteral("data"), QStringLiteral("byte"), {QStringLiteral("byte"), QStringLiteral("bytes")}, 8.0, 0.0},
        {QStringLiteral("data"), QStringLiteral("kb"), {QStringLiteral("kb"), QStringLiteral("kilobyte"), QStringLiteral("kilobytes")}, 8000.0, 0.0},
        {QStringLiteral("data"), QStringLiteral("mb"), {QStringLiteral("mb"), QStringLiteral("megabyte"), QStringLiteral("megabytes")}, 8e6, 0.0},
        {QStringLiteral("data"), QStringLiteral("gb"), {QStringLiteral("gb"), QStringLiteral("gigabyte"), QStringLiteral("gigabytes")}, 8e9, 0.0},
        {QStringLiteral("data"), QStringLiteral("tb"), {QStringLiteral("tb"), QStringLiteral("terabyte"), QStringLiteral("terabytes")}, 8e12, 0.0},
        {QStringLiteral("data"), QStringLiteral("pb"), {QStringLiteral("pb"), QStringLiteral("petabyte"), QStringLiteral("petabytes")}, 8e15, 0.0},
        {QStringLiteral("data"), QStringLiteral("kib"), {QStringLiteral("kib"), QStringLiteral("kibibyte"), QStringLiteral("kibibytes")}, 8192.0, 0.0},
        {QStringLiteral("data"), QStringLiteral("mib"), {QStringLiteral("mib"), QStringLiteral("mebibyte"), QStringLiteral("mebibytes")}, 8388608.0, 0.0},
        {QStringLiteral("data"), QStringLiteral("gib"), {QStringLiteral("gib"), QStringLiteral("gibibyte"), QStringLiteral("gibibytes")}, 8589934592.0, 0.0},
        {QStringLiteral("data"), QStringLiteral("tib"), {QStringLiteral("tib"), QStringLiteral("tebibyte"), QStringLiteral("tebibytes")}, 8796093022208.0, 0.0},
        {QStringLiteral("data"), QStringLiteral("pib"), {QStringLiteral("pib"), QStringLiteral("pebibyte"), QStringLiteral("pebibytes")}, 9007199254740992.0, 0.0},

        // angle
        {QStringLiteral("angle"), QStringLiteral("rad"), {QStringLiteral("rad"), QStringLiteral("radian"), QStringLiteral("radians")}, 1.0, 0.0},
        {QStringLiteral("angle"), QStringLiteral("deg"), {QStringLiteral("deg"), QStringLiteral("degree"), QStringLiteral("degrees"), QStringLiteral("°")}, 0.017453292519943295, 0.0},
        {QStringLiteral("angle"), QStringLiteral("grad"), {QStringLiteral("grad"), QStringLiteral("gradian"), QStringLiteral("gradians"), QStringLiteral("gon")}, 0.015707963267948967, 0.0},
        {QStringLiteral("angle"), QStringLiteral("turn"), {QStringLiteral("turn"), QStringLiteral("turns"), QStringLiteral("rev"), QStringLiteral("revolution"), QStringLiteral("revolutions")}, 6.283185307179586, 0.0},
        {QStringLiteral("angle"), QStringLiteral("arcmin"), {QStringLiteral("arcmin"), QStringLiteral("arcminute"), QStringLiteral("arcminutes")}, 0.0002908882086657216, 0.0},
        {QStringLiteral("angle"), QStringLiteral("arcsec"), {QStringLiteral("arcsec"), QStringLiteral("arcsecond"), QStringLiteral("arcseconds")}, 4.84813681109536e-6, 0.0},
    };
    return table;
}

const UnitDef *findUnit(const QString &raw, QString *input)
{
    const QString needle = raw.trimmed().toLower();
    if (input)
        *input = needle;
    for (const UnitDef &def : unitTable()) {
        for (const QString &alias : def.aliases) {
            if (alias.toLower() == needle)
                return &def;
        }
    }
    return nullptr;
}

} // namespace

UnitResult UnitConverter::convert(double value, const QString &from, const QString &to)
{
    UnitResult result;

    QString fromInput;
    QString toInput;
    const UnitDef *fromDef = findUnit(from, &fromInput);
    const UnitDef *toDef = findUnit(to, &toInput);

    if (!fromDef) {
        result.error = QStringLiteral("unknown unit \"%1\"").arg(fromInput);
        return result;
    }
    if (!toDef) {
        result.error = QStringLiteral("unknown unit \"%1\"").arg(toInput);
        return result;
    }

    if (fromDef->category != toDef->category) {
        result.error = QStringLiteral("cannot convert %1 (%2) to %3 (%4)")
                           .arg(fromDef->canonical)
                           .arg(fromDef->category)
                           .arg(toDef->canonical)
                           .arg(toDef->category);
        return result;
    }

    result.fromUnit = fromDef->canonical;
    result.toUnit = toDef->canonical;
    result.category = fromDef->category;

    if (!std::isfinite(value)) {
        result.error = QStringLiteral("value must be a finite number");
        return result;
    }

    if (fromDef->canonical == toDef->canonical) {
        result.ok = true;
        result.value = value;
        return result;
    }

    const double base = value * fromDef->factor + fromDef->offset;
    const double converted = (base - toDef->offset) / toDef->factor;
    if (!std::isfinite(converted)) {
        result.error = QStringLiteral("result is not a finite number");
        return result;
    }

    result.ok = true;
    result.value = converted;
    return result;
}

QStringList UnitConverter::categories()
{
    return {
        QStringLiteral("length"),
        QStringLiteral("mass"),
        QStringLiteral("temperature"),
        QStringLiteral("volume"),
        QStringLiteral("area"),
        QStringLiteral("speed"),
        QStringLiteral("pressure"),
        QStringLiteral("energy"),
        QStringLiteral("power"),
        QStringLiteral("time"),
        QStringLiteral("data"),
        QStringLiteral("angle"),
    };
}
