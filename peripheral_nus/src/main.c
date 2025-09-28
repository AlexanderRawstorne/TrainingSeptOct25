/*
 * Copyright (c) 2024 Croxel, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/services/nus.h>
#include <zephyr/bluetooth/conn.h>						//2 
#include <zephyr/bluetooth/hci.h>						//2
#include <zephyr/drivers/uart.h>						//3	

#include <zephyr/device.h>								//4
#include <zephyr/devicetree.h>
#include <zephyr/drivers/sensor.h>

static const struct device *my_sensor; 					//4		

#define DEVICE_NAME		CONFIG_BT_DEVICE_NAME
#define DEVICE_NAME_LEN		(sizeof(DEVICE_NAME) - 1)



static const struct bt_data ad[] = {
	BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
	BT_DATA(BT_DATA_NAME_COMPLETE, DEVICE_NAME, DEVICE_NAME_LEN),
};

static const struct bt_data sd[] = {
	BT_DATA_BYTES(BT_DATA_UUID128_ALL, BT_UUID_NUS_SRV_VAL),
};


// Connection callback handler							//2
static void connected(struct bt_conn *conn, uint8_t err) 
{
    if (err) {
        printk("Connection failed (err %u)\n", err);
        return;
    }

    printk("Connected\n");

    // Get connection info
    struct bt_conn_info info;
    err = bt_conn_get_info(conn, &info);
    if (err) {
        printk("Failed to get connection info (err %u)\n", err);
        return;
    }

    // Print connection parameters 
    printk("Connection parameters: interval .%d ms latency %d timeout %d ms\n",
		   info.le.interval+(info.le.interval>>2),
           info.le.latency,
           info.le.timeout * 10);
}

// Disconnection callback handler  						//2
static void disconnected(struct bt_conn *conn, uint8_t reason)
{
    printk("Disconnected (reason %u) %s\n", reason,bt_hci_err_to_str(reason));
}


// Disconnection recycled callback to reinitiate advertising	//2
static void recycled(void)
{
	int err;
    printk("Disconnect complete, restart adverts\n");
	err = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));
	if (err) printk("Failed to start advertising: %d\n", err);
}




// Define connection callbacks structure				//2
// Callback structure for connection events
static struct bt_conn_cb conn_callbacks = {
    .connected = connected,
    .disconnected = disconnected,
	.recycled = recycled,
};


// Com port stuff												//3
#define UART_BUF_SIZE 1024
static const struct device *const uart30_dev = DEVICE_DT_GET(DT_NODELABEL(uart30));
static uint8_t uart_buf[UART_BUF_SIZE];


static void notif_enabled(bool enabled, void *ctx)
{
	ARG_UNUSED(ctx);

	printk("%s() - %s\n", __func__, (enabled ? "Enabled" : "Disabled"));
}

static void received(struct bt_conn *conn, const void *data, uint16_t len, void *ctx)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(ctx);

	printk("%s() - Len: %d, Message: %.*s\n", __func__, len, len, (char *)data);
	 
	uart_irq_tx_enable(uart30_dev);								// 3
	uart_fifo_fill(uart30_dev, (uint8_t *)data, len);
}

struct bt_nus_cb nus_listener = {
	.notif_enabled = notif_enabled,
	.received = received,
};


//Uart30 interrupt routine										//3
static void uart30_cb(const struct device *dev, void *user_data)
{
    uint8_t c;
    
    if (!uart_irq_update(uart30_dev)) return;

    if (uart_irq_rx_ready(uart30_dev)) 
	{
        while (uart_fifo_read(uart30_dev, &c, 1) == 1) 
			{
            uart_buf[0] = c;
            bt_nus_send(NULL, uart_buf, 1);
        	}
    }
	
	if (uart_irq_tx_ready(uart30_dev)) uart_irq_tx_disable(uart30_dev);
}




int main(void)
{
	int err;

	printk("Sample - Bluetooth Peripheral NUS\n");


	//UART30 init												//3	
	if (!device_is_ready(uart30_dev)) {
        printk("UART device not ready\n");
        return -1;
    }

	// Setup UART												//3	
    uart_irq_callback_set(uart30_dev, uart30_cb);				
    uart_irq_rx_enable(uart30_dev);
	
	// Register connection callbacks			//2
    bt_conn_cb_register(&conn_callbacks);

	err = bt_nus_cb_register(&nus_listener, NULL);
	if (err) {
		printk("Failed to register NUS callback: %d\n", err);
		return err;
	}

	err = bt_enable(NULL);
	if (err) {
		printk("Failed to enable bluetooth: %d\n", err);
		return err;
	}

	err = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));
	if (err) 
		{
		printk("Failed to start advertising: %d\n", err);
		return err;
		}


	// ADD SENSOR INIT							//4		
	my_sensor = DEVICE_DT_GET(DT_NODELABEL(my_sensor));
	if (my_sensor == NULL) 
		{
		printk("BMP280 not found.");
		return -1;
		} 
	else 
		{
		printk("Found device \"%s\"\n", my_sensor->name);
		printk("BOSCH BMP280 Sensor initialized.\n");
		}
	if (my_sensor->state->init_res != 0) 
		{
		printk("Device \"%s\" not ready.\n", my_sensor->name);
		return -1;
		}
	else 
		{
		printk("Device \"%s\" is ready.\n", my_sensor->name);
		}

	printk("Initialization complete\n");

	//Setup sensor variables 						//4
	static struct sensor_value temp, press;
	char sensor_msg_buf[100];


	while (true) {
		const char *hello_world = "Hello World!\n";

		k_sleep(K_SECONDS(3));
		// Read sensor data							//4
		sensor_sample_fetch(my_sensor);
	 	sensor_channel_get(my_sensor, SENSOR_CHAN_AMBIENT_TEMP, &temp);
		sensor_channel_get(my_sensor, SENSOR_CHAN_PRESS, &press);
		printk("From sensor \"%s\" -> Temperature: %d.%06d; Pressure: %d.%06d;\n",my_sensor->name,temp.val1, temp.val2,press.val1,press.val2);

		//Send the data over BLE					//4
		snprintf(sensor_msg_buf, sizeof(sensor_msg_buf),"Temp : %d.%06d", temp.val1, temp.val2);
		err = bt_nus_send(NULL, sensor_msg_buf, strlen(sensor_msg_buf));
		snprintf(sensor_msg_buf, sizeof(sensor_msg_buf),"Press: %d.%06d", press.val1, press.val2);
		err = bt_nus_send(NULL, sensor_msg_buf, strlen(sensor_msg_buf));


		//err = bt_nus_send(NULL, hello_world, strlen(hello_world));			//3
		//printk("Data send - Result: %d\n", err);

		if (err < 0 && (err != -EAGAIN) && (err != -ENOTCONN)) {
			return err;
		}
	}

	return 0;
}
