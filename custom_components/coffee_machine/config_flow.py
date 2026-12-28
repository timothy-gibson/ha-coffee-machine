"""Config and options flow for the Coffee Machine integration."""

from __future__ import annotations

from typing import Any

import voluptuous as vol

from homeassistant.config_entries import ConfigFlow, ConfigFlowResult, OptionsFlow
from homeassistant.const import CONF_NAME
from homeassistant.core import callback
from homeassistant.helpers import selector

from .const import (
    CONF_ACTIVITY_WINDOW,
    CONF_MIN_HEATING,
    CONF_PHOTO,
    CONF_POWER,
    CONF_SLEEP_TIMEOUT,
    CONF_SWITCH,
    CONF_THRESHOLD,
    CONF_WAKE_OFF,
    DEFAULT_ACTIVITY_WINDOW,
    DEFAULT_MIN_HEATING,
    DEFAULT_NAME,
    DEFAULT_SLEEP_TIMEOUT,
    DEFAULT_THRESHOLD,
    DEFAULT_WAKE_OFF,
    DOMAIN,
)

# An uploaded picture, as the media selector names it and as Home Assistant serves it.
UPLOAD_MEDIA = "media-source://image_upload/"
UPLOAD_URL = "/api/image/serve/"


def _photo_selector() -> selector.Selector:
    """An upload field, or a text field for the address where Home Assistant has no upload field yet."""
    try:
        return selector.MediaSelector({"accept": ["image/*"], "image_upload": True})
    except vol.Invalid:  # before Home Assistant 2026.10
        return selector.TextSelector()


def _photo_to_url(photo: Any) -> str | None:
    """The address to keep for what the photo field holds. Raises ValueError for media that was not uploaded."""
    if isinstance(photo, dict):
        media_id = photo.get("media_content_id", "")
        if not media_id:
            return None
        image_id = media_id.removeprefix(UPLOAD_MEDIA)
        if image_id == media_id or not image_id or "/" in image_id:
            raise ValueError("not an uploaded picture")
        return f"{UPLOAD_URL}{image_id}/original"
    return (photo or "").strip() or None


def _url_to_photo(url: Any, field: selector.Selector) -> Any:
    """What the photo field shows for the kept address."""
    if not isinstance(url, str) or isinstance(field, selector.TextSelector):
        return url
    if not url.startswith(UPLOAD_URL):
        return None
    image_id = url.removeprefix(UPLOAD_URL).split("/")[0]
    return {
        "media_content_id": f"{UPLOAD_MEDIA}{image_id}",
        "media_content_type": "image/png",
        "metadata": {
            "title": "Photo",
            "thumbnail": f"{UPLOAD_URL}{image_id}/256x256",
            "media_class": "image",
        },
    }


def _clean(user_input: dict[str, Any]) -> tuple[dict[str, Any], dict[str, str]]:
    """The settings to keep, and the errors to show."""
    settings = dict(user_input)
    try:
        photo = _photo_to_url(settings.pop(CONF_PHOTO, None))
    except ValueError:
        return user_input, {CONF_PHOTO: "photo_not_uploaded"}
    if photo:
        settings[CONF_PHOTO] = photo
    return settings, {}


def _number(minimum: float, maximum: float, step: float, unit: str | None = None):
    config = selector.NumberSelectorConfig(
        min=minimum,
        max=maximum,
        step=step,
        mode=selector.NumberSelectorMode.BOX,
    )
    # unit_of_measurement must be a string if present — passing None makes the
    # selector fail validation and the flow returns "400: Bad Request".
    if unit is not None:
        config["unit_of_measurement"] = unit
    return selector.NumberSelector(config)


def _settings_schema(defaults: dict[str, Any]) -> dict:
    photo_field = _photo_selector()
    return {
        vol.Required(CONF_SWITCH, default=defaults.get(CONF_SWITCH, vol.UNDEFINED)): (
            selector.EntitySelector(
                selector.EntitySelectorConfig(domain=["switch", "light", "input_boolean"])
            )
        ),
        vol.Required(CONF_POWER, default=defaults.get(CONF_POWER, vol.UNDEFINED)): (
            selector.EntitySelector(selector.EntitySelectorConfig(domain="sensor"))
        ),
        vol.Required(
            CONF_THRESHOLD, default=defaults.get(CONF_THRESHOLD, DEFAULT_THRESHOLD)
        ): _number(0, 5000, 0.01),
        vol.Required(
            CONF_SLEEP_TIMEOUT,
            default=defaults.get(CONF_SLEEP_TIMEOUT, DEFAULT_SLEEP_TIMEOUT),
        ): _number(1, 240, 1, "min"),
        vol.Required(
            CONF_WAKE_OFF, default=defaults.get(CONF_WAKE_OFF, DEFAULT_WAKE_OFF)
        ): _number(1, 30, 1, "s"),
        vol.Required(
            CONF_MIN_HEATING,
            default=defaults.get(CONF_MIN_HEATING, DEFAULT_MIN_HEATING),
        ): _number(0, 900, 5, "s"),
        vol.Required(
            CONF_ACTIVITY_WINDOW,
            default=defaults.get(CONF_ACTIVITY_WINDOW, DEFAULT_ACTIVITY_WINDOW),
        ): _number(0, 600, 5, "s"),
        # A suggested value rather than a default, so the field can be emptied.
        vol.Optional(
            CONF_PHOTO,
            description={
                "suggested_value": _url_to_photo(defaults.get(CONF_PHOTO), photo_field)
            },
        ): photo_field,
    }


class CoffeeMachineConfigFlow(ConfigFlow, domain=DOMAIN):
    """Set up a coffee machine."""

    VERSION = 1

    async def async_step_user(self, user_input: dict[str, Any] | None = None) -> ConfigFlowResult:
        errors: dict[str, str] = {}
        if user_input is not None:
            await self.async_set_unique_id(user_input[CONF_SWITCH])
            self._abort_if_unique_id_configured()
            settings, errors = _clean(user_input)
            if not errors:
                name = settings.pop(CONF_NAME)
                return self.async_create_entry(title=name, data={}, options=settings)

        current = user_input or {}
        schema = vol.Schema(
            {
                vol.Required(CONF_NAME, default=current.get(CONF_NAME, DEFAULT_NAME)): str,
                **_settings_schema(current),
            }
        )
        return self.async_show_form(step_id="user", data_schema=schema, errors=errors)

    @staticmethod
    @callback
    def async_get_options_flow(config_entry) -> OptionsFlow:
        return CoffeeMachineOptionsFlow()


class CoffeeMachineOptionsFlow(OptionsFlow):
    """Change plug, sensor, threshold and timeouts after setup."""

    async def async_step_init(self, user_input: dict[str, Any] | None = None) -> ConfigFlowResult:
        errors: dict[str, str] = {}
        if user_input is not None:
            settings, errors = _clean(user_input)
            if not errors:
                return self.async_create_entry(data=settings)

        current = user_input or {**self.config_entry.data, **self.config_entry.options}
        return self.async_show_form(
            step_id="init",
            data_schema=vol.Schema(_settings_schema(current)),
            errors=errors,
        )
