#pragma once
#include "text.h"
#include <roapi.h>

namespace arcsec
{
class Apartment
{
  public:
    explicit Apartment(RO_INIT_TYPE type = RO_INIT_MULTITHREADED)
    {
        check(RoInitialize(type), "Cannot initialize Windows services");
    }
    ~Apartment()
    {
        RoUninitialize();
    }
    Apartment(const Apartment &) = delete;
    Apartment &operator=(const Apartment &) = delete;
};
} // namespace arcsec
