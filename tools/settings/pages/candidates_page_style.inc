R"CSS(
.modernime-settings .modernime-group-label {
    font-size: 13px;
    font-weight: 500;
    color: @insensitive_fg_color;
    margin: 10px 0 0 4px;
}
.modernime-settings .modernime-preview-card {
    background-color: @theme_base_color;
    border: 1px solid @borders;
    border-radius: 12px;
    box-shadow: none;
    padding: 0;
}
.modernime-settings .modernime-preview-card .modernime-preview-stage {
    border: none;
    box-shadow: none;
    background-color: @theme_base_color;
    border-radius: 11px 11px 0 0;
    padding: 20px 24px 12px;
    transition: background-color 180ms ease-out;
}
.modernime-settings .modernime-preview-stage.modernime-preview-stage-light {
    background-color: #f1f2f4;
}
.modernime-settings .modernime-preview-stage.modernime-preview-stage-dark {
    background-color: #2b2d31;
}
.modernime-settings .modernime-letter-opening {
    font-size: 17px;
    font-weight: 400;
    color: @insensitive_fg_color;
    padding-bottom: 6px;
}
.modernime-settings .modernime-composition-text {
    font-size: 17px;
    font-weight: 400;
    color: @theme_fg_color;
}
.modernime-settings .modernime-preview-stage-light .modernime-letter-opening {
    color: #5b636e;
}
.modernime-settings .modernime-preview-stage-dark .modernime-letter-opening {
    color: #a09e98;
}
.modernime-settings .modernime-preview-stage-light .modernime-composition-text {
    color: #1c2026;
}
.modernime-settings .modernime-preview-stage-dark .modernime-composition-text {
    color: #ecebe7;
}
.modernime-settings .modernime-preview-tools {
    border-top: 1px solid @borders;
    padding: 10px 24px 14px;
}
.modernime-settings .modernime-client-theme-grid {
    padding: 14px 16px 16px;
}
.modernime-settings button.modernime-client-theme-tile {
    background-image: none;
    background-color: @modernime_control_surface;
    border-radius: 10px;
    border: 1px solid @borders;
    padding: 0;
    min-width: 0;
    box-shadow: none;
}
.modernime-settings button.modernime-client-theme-tile:checked {
    border: 1px solid @modernime_nav_fg_color;
    background-color: @modernime_control_surface;
    box-shadow: none;
}
.modernime-settings .modernime-client-theme-caption {
    min-height: 30px;
    border-radius: 0 0 9px 9px;
    font-size: 13px;
    padding: 0 8px;
}
.modernime-settings button.modernime-client-theme-tile:checked .modernime-client-theme-caption {
    background-color: @modernime_accent_surface;
    color: @modernime_nav_fg_color;
    font-weight: 600;
}
.modernime-settings button.modernime-client-theme-tile:checked .modernime-client-theme-caption label {
    color: @modernime_nav_fg_color;
}
.modernime-settings button.modernime-client-theme-tile:checked .modernime-client-theme-check {
    color: @modernime_nav_fg_color;
}
.modernime-settings .modernime-candidate-theme-grid {
    padding: 12px 16px 16px;
}
.modernime-settings button.modernime-theme-tile {
    min-height: 38px;
    padding: 0 8px;
    border-radius: 8px;
    box-shadow: none;
}
.modernime-settings button.modernime-theme-tile:checked {
    border-color: @modernime_nav_fg_color;
}
.modernime-settings button.modernime-theme-tile:checked .modernime-candidate-theme-check {
    color: @modernime_nav_fg_color;
}
)CSS"
