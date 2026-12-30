/* Card I/O adapter for FUJIMOD/NETWORKS.JSN through lib/cardio. */
#include "x70_wifi_card.h"

int x70_wifi_networks_card_load(struct x70_wifi_networks_card *card)
{
    if (card == 0)
        return X70_WIFI_ERROR_ARGUMENT;
    if (card->state == 1 || card->state == 2)
        return X70_WIFI_ERROR_BUSY;
    card->state = 1;
    card->error = 0;
    card->medium = FM_CardioCurrentMedium();
    if ((card->transfer && !card->transfer(card->text, sizeof card->text, 0)) ||
        FM_Cardio_read(&card->job, X70_WIFI_NETWORKS_FOLDER,
                        X70_WIFI_NETWORKS_NAME, card->text,
                        (int)sizeof(card->text)) != 0) {
        card->state = 4;
        card->error = X70_WIFI_ERROR_STOCK;
        return X70_WIFI_ERROR_STOCK;
    }
    return X70_WIFI_OK;
}

int x70_wifi_networks_card_save(struct x70_wifi_networks_card *card)
{
    int length;
    if (card == 0)
        return X70_WIFI_ERROR_ARGUMENT;
    if (card->state == 1 || card->state == 2)
        return X70_WIFI_ERROR_BUSY;
    length = x70_wifi_networks_format(card->text, (int)sizeof(card->text));
    if (length < 0) {
        card->state = 4;
        card->error = length;
        return length;
    }
    card->state = 2;
    card->error = 0;
    if ((card->transfer && !card->transfer(card->text, sizeof card->text, 0)) ||
        FM_Cardio_write(&card->job, card->medium, X70_WIFI_NETWORKS_FOLDER,
                         X70_WIFI_NETWORKS_NAME, card->text, length) != 0) {
        card->state = 4;
        card->error = X70_WIFI_ERROR_STOCK;
        return X70_WIFI_ERROR_STOCK;
    }
    return X70_WIFI_OK;
}

int x70_wifi_networks_card_poll(struct x70_wifi_networks_card *card)
{
    int result;
    if (card == 0)
        return X70_WIFI_ERROR_ARGUMENT;
    if (card->state == 3)
        return 1;
    if (card->state == 4)
        return card->error != 0 ? card->error : X70_WIFI_ERROR_STOCK;
    if (card->state != 1 && card->state != 2)
        return X70_WIFI_ERROR_STATE;
    if (card->job.state == FM_CARDIO_FAILED) {
        if (card->state == 1 && card->job.status == 6) {
            x70_wifi_networks_clear();
            card->state = 3;
            return 1;
        }
        card->state = 4;
        card->error = X70_WIFI_ERROR_STOCK;
        return card->error;
    }
    if (card->job.state != FM_CARDIO_DONE)
        return 0;
    if (card->state == 1) {
        if (card->transfer && !card->transfer(card->text, sizeof card->text, 1)) {
            card->state = 4;
            card->error = X70_WIFI_ERROR_STOCK;
            return card->error;
        }
        result = x70_wifi_networks_parse(card->text, card->job.length);
        if (result < 0) {
            card->state = 4;
            card->error = result;
            return result;
        }
    }
    card->state = 3;
    return 1;
}
