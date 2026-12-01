package rhine.music.database

import org.junit.Assert.assertEquals
import org.junit.Test

class StartupConsentTest {
    @Test fun `explicit permission is required in both contracted regions`() {
        assertEquals(StartupConsent.Prompt(GeoIp.REGION_CN), StartupConsent.fromProbe(GeoIp.REGION_CN))
        assertEquals(StartupConsent.Prompt(GeoIp.REGION_EU), StartupConsent.fromProbe(GeoIp.REGION_EU))
        assertEquals(StartupConsent.Allowed(GeoIp.REGION_OTHER), StartupConsent.fromProbe(GeoIp.REGION_OTHER))
    }

    @Test fun `a region alone cannot replace permission across launches`() {
        assertEquals(StartupConsent.Probe, StartupConsent.fromStored(emptyMap<String, Any>()))
        assertEquals(StartupConsent.Probe, StartupConsent.fromStored(mapOf("region" to GeoIp.REGION_OTHER)))
        assertEquals(StartupConsent.Probe, StartupConsent.fromStored(mapOf("granted" to false, "region" to GeoIp.REGION_CN)))
        assertEquals(StartupConsent.Allowed(GeoIp.REGION_CN), StartupConsent.fromStored(mapOf("granted" to true, "region" to GeoIp.REGION_CN)))
        assertEquals(StartupConsent.Allowed(GeoIp.REGION_EU), StartupConsent.fromStored(mapOf("granted" to true, "region" to GeoIp.REGION_EU)))
    }
}
