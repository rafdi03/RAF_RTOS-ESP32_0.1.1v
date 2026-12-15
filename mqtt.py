import paho.mqtt.client as mqtt
c = mqtt.Client()
c.on_connect = lambda u, f: c.subscribe('device/esp32-dev-01-a1b2/#')
c.on_message = lambda u, f, msg: print(msg.topic, msg.payload.decode())
c.connect('broker.emqx.io', 1883)
c.loop_forever()